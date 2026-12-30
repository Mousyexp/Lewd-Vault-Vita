// Videos on the Vita, behind one small API (video.h), two ways:
//
//  * our own player, for everything it can: FFmpeg reads the file (MP4, MKV, WebM, AVI) and decodes
//    the sound (AAC, Opus, Vorbis...); the pictures are decoded ahead of the screen, on threads of
//    their own, into frames the GPU draws from as they are:
//      - H.264 by the Vita's hardware (sceAvcdec, as Moonlight's Vita port uses it): the container's
//        length-prefixed packets are turned into start codes here, the stream's SPS and PPS put in
//        front of each key frame. Up to 1920 x 1088, either way round. Sixty a second of 720p or more can
//        be too many for it: every other one is shown then, evenly (pace.h, LvThin).
//      - everything else by FFmpeg: VP8, VP9, AV1, HEVC, MPEG-4 (XviD, DivX), H.263, old AVIs, 3GPs, WMVs
//        and the like, and an H.264 the hardware doesn't take, three pictures at a time, on all three
//        cores. Before it falls behind the blocks' edges are left unsmoothed (soft_rough), then every
//        other picture; the sound keeps going.
//      - one that's more than all three cores can decode in time (4K, HEVC in full HD of sixty a second) is
//        made ready first (ready.h), and played from there: weigh, make_open.
//    Their colours stay as decoded (brightness, and colour at half the size: NV12), a third of the
//    memory of RGBA; the GPU works them out as it draws. All of it lives in memory of its own (vmem.h),
//    which no other part of the app can use up.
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
#include "ahead.h"
#include "avc_big.h"
#include "avc_four.h"
#include "avc_steps.h"
#include "avc_times.h"
#include "bigmem.h"
#include "h264_sps.h"
#include "less.h"
#include "pace.h"
#include "quiet.h"
#include "ready.h"
#include "small.h"
#include "spare.h"
#include "stretch.h"
#include "vmem.h"
#include "../core/card.h"
#include "../core/lvcrypt.h"
#include "../core/threads.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include "sound_of.h"
#include <malloc.h>
#include "../core/quick.h"
#include <psp2/audioout.h>
#include <psp2/avplayer.h>
#include <psp2/gxm.h>
#include <psp2/io/devctl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

volatile int64_t lv_video_vsync_us;
int lv_video_even = 1; // (Settings › Even motion)

// (in the stub library, not in the SDK's header)
int sceAvPlayerStreamCount(SceAvPlayerHandle h);
// (what it still holds, handed over a picture a call; and thrown away. By names of our own, for the day the header has them)
int avc_hand_over(SceAvcdecCtrl *c, SceAvcdecArrayPicture *out) __asm__("sceAvcdecDecodeStop");
int avc_throw_away(SceAvcdecCtrl *c) __asm__("sceAvcdecDecodeFlush");
// (what it's set up by, once more: as the system's own programs do it, and as what's inside them does (AVC_WAY))
extern __typeof__(sceVideodecInitLibrary) avc_init_own __asm__("sceVideodecInitLibraryNongameapp"), avc_init_in __asm__("sceVideodecInitLibraryInternal");
extern __typeof__(sceAvcdecQueryDecoderMemSize) avc_room_own __asm__("sceAvcdecQueryDecoderMemSizeNongameapp"), avc_room_in __asm__("sceAvcdecQueryDecoderMemSizeInternal");
extern __typeof__(sceAvcdecCreateDecoder) avc_make_own __asm__("sceAvcdecCreateDecoderNongameapp"), avc_make_in __asm__("sceAvcdecCreateDecoderInternal");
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
#define SHOWN 3    // (frames kept for the pictures last shown, which the GPU may still be drawing; the rest of them are for those ahead)
#define DECODERS 3 // (pictures decoded at a time in software, each on a thread of its own)
#define VQ_N 600   // (the pictures' packets read ahead of the decoder, at most: twenty seconds at 30 a second)
#define VQ_BYTES (6u << 20) // (...and this much of them)
#define SQ_N 1200
#define SQ_BYTES (2u << 20) // (and the sound's, while it plays faster: as long)
#define SEEK_UNSEEN_US 500000 // (a seek's pictures before the place asked for are shown once it has taken this long)

// the clock held still (hold)
enum { HOLD_NONE, HOLD_START, HOLD_NET, HOLD_SCRUB };

// The H.264 hardware: its library started, its decoder made, one of the ways there are (AVC_WAY), for pictures like q
// (with room behind what's said of them here, should one of the ways look at more)
typedef struct { SceAvcdecCtrl ctl; union { SceAvcdecQueryDecoderInfo is; uint32_t room[16]; } q; int way, lib, dec; } Avc;
// What it does with the pictures it's given, that way: found out with a few made for that, once a run (avc_check)
typedef struct {
  int known, works, nv12, places, how, shown; // (how: whose time a picture gets (avc_times.h); shown: they come in the order they're shown)
  int ends;   // (asked, it hands over all it still holds: 1, 2 it needs a new decoder after that)
  int clears; // (told to throw that away, it does)
  int over;   // (what it holds when a key frame comes, it still hands over)
  int gaps;   // (pictures nothing else needs left out, the others come as they always do)
  int held;   // (how many stay in there)
} AvcAs;
// The index of a file that's still coming, for the system player, which says neither where it reads nor where it
// starts from when it's sent somewhere: read by our own reader before it's opened (found_in)
typedef struct Found {
  LvPlaces pl[2]; int two;                             // (where its times are, as LvVideo's own)
  uint64_t ms;                                         // (how long it is)
  int64_t first, last;                                 // (where in the file its pictures and its sound begin, and end)
  int nkey; struct { int64_t pos; int32_t ms; } key[]; // (the pictures it can start from, with the sound beside each)
} Found;
// Where one made ready is, or will be: its file, by the name of the video it's made of, and the key it's encrypted with
typedef struct { char to[200], part[210]; uint8_t key[32]; int has_key, once; uint64_t name; } Made; // (part: while it's being made; once: not to be found there afterwards)

struct LvVideo {
  unsigned id;
  int sw; // 0: sceAvPlayer, 1: our own player
  int opening, closed; // (it isn't open yet; what it holds has been let go of)
  LvReady *maker; Made made; // (what it plays is being made, by this: ready.h)
  char was[64];              // (what that's made of, in words)
  LvFile lf; int file_run;        // (file_run: its threads read it by now, and stop with `run`)
  uint8_t key[32];
  int has_key;
  volatile int loop;
  volatile int volume;
  volatile int run;
  volatile int paused;
  volatile int speed; // percent: 100, 200, 400 (four times as fast plays without sound)
  LvRate rate;        // (what it really goes at: faster only as far as its pictures come that fast (pace.h). Ours only)
  int w, h;
  volatile uint64_t duration;
  vita2d_texture tex;  // (sceAvPlayer: points at its frame)
  vita2d_texture *rgb; // (our own: the frame shown)
  int has_frame;

  // ---- sceAvPlayer ----
  SceAvPlayerHandle h_av;
  volatile int ready, failed;
  SceUID add_thread, audio_thread, av_sem; // (the first opens the file, then it's who sends the player elsewhere: av_sem, there's something to do)
  int av_shown;                   // (its first picture has come: a jump asked before waits for it, seek_to)
  int av_stands;                  // (what it was told last: to stand still)
  volatile int av_job;            // (sent elsewhere: 1 it's being told, and nothing else is asked of it meanwhile; 2 it has been)
  int64_t av_to, av_from, av_was; // (the time it's sent to; from where on in the file that is; what was asked for, seek_to)
  int64_t av_left;                // (where it read before: a read there may still be under way. -1: it has read at the new place since)
  int64_t av_asked;               // (when it was sent there; how long it has played since)
  int av_new;                     // (its first picture there hasn't come yet: it plays for that, paused or not)
  int av_piece;                   // (the most it reads at a time: a part of that is of no use to it)
  struct Found *found;            // (the file's index, while it's still coming)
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
  int64_t pics_ms;           // (how long its pictures go on, 0: not known. Its sound can be longer)
  volatile int cut; int64_t cut_at; // (told to go round no more, with rounds to come read already: those are gone, and the reader's to take it for the
                             //  end; no picture from that time on is shown, INT64_MAX: all are)
  int64_t loop_at, loop_len; // (a looping video is read round and round without a stop, its times going on: where this round started, how long one is)
  volatile int eof;          // (read to the end)
  volatile int ended;        // (...and all of it played)
  int64_t opened_us;         // (when it was opened: a picture that never starts moving is given up on)
  volatile int moved;        // (its time has gone past the start at least once)
  // the sound
  AVCodecContext *actx;
  SwrContext *swr;
  int actx_rate, actx_fmt, actx_ch; // (what its sound comes as: swr's side of it)
  int per_s;     // (samples of it a second of the video takes: 48000, or a few more (lv_pace_samples))
  int16_t *ring; // stereo, 48 kHz
  int ring_cap, ring_r, ring_n;
  int64_t ring_end;     // (the time the next sound put there is for, in samples: sound is placed by its own time, sw_sound)
  int snd_slack;        // (how far its times may be off before that's done, in samples)
  // (faster than usual the reader's far ahead, for the pictures: their sound's kept as it was read, and decoded as the ring has room)
  AVPacket *aq[SQ_N]; int64_t aq_round[SQ_N]; char aq_new[SQ_N]; // (with each: loop_at as it was read; the first after a jump in the file)
  int aq_r, aq_n, aq_tight; size_t aq_bytes;
  LvStretch fast;       // (what's heard then)
  int mute;             // (it ran out with pictures still to come: the clock goes on in silence, sw_sound_over)
  volatile int dry;     // (it ran out and more is coming: the clock waits)
  // the clock
  volatile int64_t clock_us;      // where it started, microseconds (a seek moves it)
  volatile uint64_t played;       // samples out since then
  volatile int64_t played_at;     // (when the last block went out: the clock between blocks)
  int64_t wall_start;             // (no sound, or played fast: the wall clock, in microseconds)
  volatile int snd_back;          // (at its usual speed again, and its sound to come back: 1 the reader's to fetch it from where the pictures
                                  //  are, 2 it's on its way; the wall clock till then)
  int64_t vq_round, vq_pos, skip_round, skip_pos; // (the last picture's packet queued: which round it's of and where it's in the file; gone back for
                                  //  the sound, those up to there are there already. skip_pos -1: none are skipped)
  volatile unsigned clock_gen;    // (the clock started again (a seek, a new speed): a block of sound from before isn't counted)
  LvPace pace;                    // (the screen's: the drawing thread's own)
  vita2d_texture *mix;            // (the picture mixed into the one shown on this screen (lv_pace_mix), and how much of it)
  double mix_much;
  int pic_also[3];                // (what else was drawn on this screen and the two before, mixed in: the frame, -1 none)
  unsigned n_scr, n_new;          // (screens gone by while it played, and those something new was on)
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
  int64_t bar_to, bar_at;         // (where the last one asked for was to go, -1 it has got there; and when: lv_video_bar. The drawing thread's)
  int64_t scrub_at, scrub_ms, rest_at; // (when the finger dragging the bar was last heard of, where it was, since when it's there)
  volatile int64_t pos_ms;
  // the pictures' packets, and the pictures decoded ahead: each is taken when its time comes on the
  // sound's clock. (Decoded just in time, every slow picture or slow read was a visible hitch)
  AVPacket *vq[VQ_N];
  int vq_r, vq_n;
  size_t vq_bytes;
  int vbusy;                      // (the decoder has a packet in hand)
  int mem;                        // (the videos' memory (vmem.h) is this player's, and the H.264 hardware)
  uint8_t *pic[LV_PICS];          // (the frames)
  vita2d_texture pic_view[LV_PICS]; // (each as the GPU draws it)
  int pic_w[LV_PICS], pic_h[LV_PICS]; // (its picture's own size: the frame goes on past it, up to sixteens)
  int64_t pic_ms[LV_PICS];        // (its time)
  volatile uint32_t *pic_mark[LV_PICS]; int64_t pic_by[LV_PICS]; // (the hardware is still writing it: until this mark in it is gone, or that time)
  int npic;                       // (frames there are...
  uint32_t pic_cap;               //  ...and the bytes in each)
  int pic_q[LV_PICS], pic_qn;     // (decoded, waiting for their time, in the order shown)
  int64_t pic_last;               // (the latest shown since the last seek: none before it is shown any more)
  volatile int pic_front, pic_prev, pic_prev2; // (shown now and the two before: the GPU may still be drawing them, vita2d keeping two frames in flight)
  int pix_w, pix_h;               // (the size of the one shown)
  volatile int hd, full;          // (its colours: BT.709's, as HD has them, not BT.601's; from 0 to 255, not 16 to 235)
  // ---- H.264 in hardware (sceAvcdec) ----
  int pictures; // (only its pictures are wanted, no clock and no sound: lv_video_open_pictures)
  volatile int *quit; // (of those: nobody wants them any more once it's 1)
  AVFrame *held[LV_PICS], *plain; // (of those, the ones decoded by the processor: only pointed at, where they are. One of a kind small.h doesn't read, made into one it does)
  void *small; size_t small_n;    // (what lv_small works in)
  int hw;                    // (the pictures are decoded by the Vita's H.264 hardware)
  Avc avc;
  const AvcAs *chip;           // (what it does)
  int avc_w16, avc_h16, avc_refs;
  int avc_lw, avc_lh; // (what the hardware's started for: that size, or one a tall one fits in (avc_open))
  int64_t av_pic_at, av_ts, av_old; // (the system player's: when its last new picture came, its time, and that of the one up when it was sent elsewhere)
  int64_t av_idle;               // (the system player: since when it's had all it asked for, and shown nothing)
  uint8_t *avc_hdr; int avc_hdr_n, avc_level, avc_nal; // (avc_level: as it was, avc_fit; 0 it's as it was)
  // (SPS and PPS with start codes; the packets' length size: 0 start codes already)
  uint8_t *avc_buf; size_t avc_cap;
  LvAvcTimes avc_t;          // (whose picture each one out of it is)
  int64_t avc_left;          // (the earliest of those still in there, or in the decoder's hands: pics_sure)
  int64_t avc_first;         // (the key frame it started from)
  int avc_fed;               // (something has gone into it since it was new, or cleared)
  LvThin thin;               // (how long its pictures take, and which are left out where that's too long: pace.h)
  int64_t vq_dts;            // (the last packet read: none after it is shown before this)
  // ---- in software ----
  AVCodecContext *vctx;
  AVFrame *vframe;
  int nolf;                  // (the smoothing of its blocks' edges left out while it's behind)
  volatile int weighing;     // (whoever opened it wants to know first how long its pictures take: weigh)
  int load_n, load_us, load_spare, load_full; // (so many of them took that long, and as many in a hundred needn't be decoded; it had time to spare)
  struct SwsContext *sws;
  int sws_w, sws_h, sws_ow, sws_oh, sws_fmt;
  // ---- a file still being downloaded (lv_video_open_growing): reads wait for its bytes ----
  LvGrow *grow;
  SceUID gfd;
  LvPlaces pl[2];            // (where in the file its times are: the whole video's, or (two) the pictures' and the sound's)
  int placed, two;           // (known from its index; else pl[0] goes by what's been read and how long it all is)
  int64_t rd_at[2], read_ms; // (up to where the pictures and the sound have been read; the time of what was read last)
  LvAhead ahead;             // (how long what's here lasts...
  int64_t ahead_at;          //  ...looked at then)
  int64_t seek_by;           // (looking for a place in a file whose index has yet to come: until then it isn't broken off, 0: not now)
  volatile int starved;      // (the reader waiting on the download's next bytes; it reads ahead, so mostly with plenty still to play)
  // ---- the clock held still while there's too little to play (sw_hold_*): at the start and after a
  //      seek, until its first picture is decoded and some sound is in; a download the playing caught
  //      up with, until enough is in again ("Buffering"); and while the bar is dragged. Playing each
  //      scrap as it came made stop-start sound and a stuttering picture ----
  volatile int hold;
  int hold_again;            // (so many times it has run dry while playing, since it began or was sought)
  int64_t hold_spare;        // (how it stood as the wait for the download began (LvAhead's), and how near its end is by now, in percent)
  volatile int hold_pct;
  volatile int buffering;    // (what the screen's told: a hold on the download, or one taking a moment)
  int64_t hold_since, hold_moved, hold_have; // (when it began; when anything last changed, and the download's bytes then)
  int hold_ring, hold_vq, hold_qn;
  unsigned st_nonref, st_stale, st_late, st_under, st_jump; int64_t st_at; // (counts for the log, every 10 s)
  unsigned n_seen, n_missed; // (pictures shown, and those there for which it was too late: lv_video_told)
  int soft_us;               // (decoding one in software, about)
  int64_t watch_at, watch_ms, watch_seen, stood_at; unsigned n_stood; // (when it last got on, and what its clock said; when it was last looked at; when it last stood still, and how often: sw_watch)
};

static int64_t now_us(void) { return (int64_t)sceKernelGetProcessTimeWide(); }
int lv_video_sys_only; // (Settings › Video player: the system player for MP4s)
static volatile int not_wanted; // (whoever asked for the one being opened has changed their mind)
void lv_video_unwanted(int on) { not_wanted = on; }
static void yuv_as(int hd, int full);
static int ext(const char *p, const char *e) {
  const char *d = strrchr(p, '.');
  return d && !strcasecmp(d + 1, e);
}
// (the last one that couldn't be opened: why, and whether it never will)
static char no_reason[96];
static int no_ever;
static void because(int ever, const char *fmt, ...) {
  va_list ap;
  no_ever = ever;
  va_start(ap, fmt); vsnprintf(no_reason, sizeof no_reason, fmt, ap); va_end(ap);
}
const char *lv_video_why(int *ever) { if (ever) *ever = no_ever && no_reason[0]; return no_reason; }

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

// (its own file. One that was open when the Vita went to sleep can't be read any more, and the card can take a moment to
//  come back: opened again then, a few times. direct: as it was opened)
static int file_read(LvVideo *v, uint64_t pos, uint8_t *buf, size_t n, int direct) {
  const uint64_t len = v->lf.len;
  const size_t want = pos >= len ? 0 : pos + n > len ? (size_t)(len - pos) : n;
  size_t got = want ? lv_read_at(&v->lf, pos, buf, want) : 0;
  for (int k = 0; got < want && k < 5; k++) {
    if (k) { if (!v->run && v->file_run) break; sceKernelDelayThread(200 * 1000); }
    LvFile f;
    const uint8_t *key = v->has_key ? v->key : NULL;
    if ((direct ? lv_open_direct(&f, v->path, key) : lv_open(&f, v->path, key)) != 0) continue;
    if (f.len != len) { lv_close(&f); break; } // (another file by now)
    LOG("the file opened again at %llu\n", (unsigned long long)pos);
    lv_close(&v->lf);
    v->lf = f;
    got = lv_read_at(&v->lf, pos, buf, want);
  }
  return (int)got;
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
static void put64(int64_t *at, int64_t x) { __atomic_store_n(at, x, __ATOMIC_RELAXED); } // (in one go: another thread reads it)
static int64_t get64(const int64_t *at) { return __atomic_load_n(at, __ATOMIC_RELAXED); }
// (up to where it has read: its pictures, and its sound by itself where that's far from them in the file)
static void av_has_read(LvVideo *v, int64_t pos, int n) {
  const Found *x = v->found;
  if (n > v->av_piece) v->av_piece = n;
  if (n <= 0 || v->av_job == 1 || (x && (pos + n <= x->first || pos >= x->last))) return; // (its index)
  const int64_t left = get64(&v->av_left);
  if (left >= 0 && llabs(pos - left) < llabs(pos - get64(&v->av_from))) return; // (the last of where it was before)
  put64(&v->av_left, -1);
  const int64_t clock = v->pos_ms;
  put64(&v->rd_at[x && x->two && llabs(pos - lv_places_pos(&x->pl[1], clock)) < llabs(pos - lv_places_pos(&x->pl[0], clock))], pos + n);
}
static int f_read(void *p, uint8_t *buf, uint64_t pos, uint32_t len) {
  LvVideo *v = p;
  if (!v->grow) return file_read(v, pos, buf, len, 0);
  const int got = grow_read(v, buf, (int64_t)pos, (int)len, 1);
  av_has_read(v, (int64_t)pos, got);
  return got;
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
      if (si.type == SCE_AVPLAYER_VIDEO) { sceAvPlayerEnableStream(v->h_av, k); if (si.duration) v->duration = si.duration; }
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
  // (from then on it's who sends it elsewhere. That takes as long as the read it's in the middle of, which may be
  //  waiting for the network: the drawing thread did it, and everything stood still with it)
  while (v->run && v->av_sem >= 0) {
    SceUInt us = 500000;
    sceKernelWaitSema(v->av_sem, 1, &us);
    if (v->run && v->av_job == 1) { sceAvPlayerJumpToTime(v->h_av, (uint64_t)v->av_to); __sync_synchronize(); v->av_job = 2; }
  }
  flag_set(v->dec_done, 1);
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
  LvVideo *v = *(LvVideo **)argp;
  int rate = 48000, ch = 2, grain = GRAIN;
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, grain, rate, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, grain, rate, SCE_AUDIO_OUT_MODE_STEREO);
  // (three buffers taken in turn: the port is still playing the block before while the next is handed
  //  over, and the one buffer written again at once, as before, could be heard half rewritten: crackle)
  int16_t *gbuf[3] = {NULL, NULL, NULL}; size_t gcap[3] = {0, 0, 0}; int gi = 0;
  if (port >= 0) { int lr[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, lr); }
  lv_quiet_look();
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
      if (gbuf[gi]) { gain_into(gbuf[gi], (const int16_t *)f.pData, n * c, lv_quiet() ? 0 : v->volume); sceAudioOutOutput(port, gbuf[gi]); gi = (gi + 1) % 3; }
      else sceAudioOutOutput(port, f.pData);
    } else sceKernelDelayThread(2000);
  }
  if (port >= 0) { sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
  for (int k = 0; k < 3; k++) free(gbuf[k]);
  flag_set(v->snd_done, 1);
  return sceKernelExitDeleteThread(0);
}

// The memory videos play in, and the hardware with it (vmem.h): 1 it's this one's. Until the one before has let go of it,
// that's helped along: whoever closed that waited 0.4 s for its threads, and nobody looked at it again before this one was
// open. This one found the chip taken then, and the system's player began beside it: at its own speed only, or with one
// picture and no more. (Whoever only wants pictures, for a card, lets one that's to be watched go first)
static volatile int chip_wanted;
static char chip_why[64]; // (why the last one wasn't played with it, "": it was)
static int chip_take(LvVideo *v) {
  if (v->mem) return 1;
  const int64_t by = now_us() + (v->pictures ? 3000000 : 8000000);
  if (!v->pictures) __sync_add_and_fetch(&chip_wanted, 1);
  while (!(v->mem = !(v->pictures && flag_get(chip_wanted)) && lv_vmem_take(0)) && now_us() < by && !(v->quit ? *v->quit : not_wanted || (v->grow && v->grow->stop))) {
    lv_video_reap();
    sceKernelDelayThread(5000);
  }
  if (!v->pictures) __sync_sub_and_fetch(&chip_wanted, 1);
  if (!v->mem) { LOG("video: the one before still has the hardware\n"); snprintf(chip_why, sizeof chip_why, "the video before still had the chip"); }
  return v->mem;
}
static int av_open(LvVideo *v) {
  static int loaded;
  if (!loaded) { sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER); loaded = 1; }
  if (!chip_take(v)) { because(0, "the video before it is still closing"); return -1; } // (it decodes with the same hardware as our own)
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
  v->av_left = -1;
  if (v->found) { v->rd_at[0] = v->found->first; v->rd_at[1] = lv_places_pos(&v->found->pl[1], 0); }
  if (v->grow && !v->grow->done) { v->hold = HOLD_NET; v->hold_since = now_us(); v->hold_spare = INT64_MIN; } // (it plays once there's enough: av_step)
  v->av_sem = sceKernelCreateSema("lv_av", 0, 0, 1, NULL);
  v->add_thread = sceKernelCreateThread("lv_av_add", av_add_main, LV_PRIO, 0x10000, 0, 0, NULL); // (64 KB: the system player reads the file's header on it)
  if (v->add_thread >= 0) sceKernelStartThread(v->add_thread, sizeof v, &v);
  else {
    if (v->av_sem >= 0) sceKernelDeleteSema(v->av_sem);
    v->av_sem = -1;
    if (sceAvPlayerAddSource(v->h_av, v->path) < 0) return -1;
  }
  v->audio_thread = sceKernelCreateThread("lv_av_sound", av_sound_main, LV_PRIO - 24, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, NULL); // (first of all, and off the drawing thread's core)
  if (v->audio_thread >= 0) sceKernelStartThread(v->audio_thread, sizeof v, &v);
  return 0;
}

static void tell(const LvVideo *v);
// (as sw_close: 0, one of its threads hasn't stopped yet)
static int av_close(LvVideo *v, int ms) {
  int64_t by = now_us() + ms * 1000LL;
  if (v->av_sem >= 0) sceKernelSignalSema(v->av_sem, 1);
  while ((v->audio_thread >= 0 && !flag_get(v->snd_done)) || (v->add_thread >= 0 && !flag_get(v->dec_done))) {
    if (now_us() >= by) { LOG("video: the system player isn't closed yet\n"); return 0; }
    sceKernelDelayThread(3000);
  }
  tell(v);
  if (v->h_av != 0) { sceAvPlayerStop(v->h_av); sceAvPlayerClose(v->h_av); v->h_av = 0; } // (an address: negative as an int)
  if (v->av_sem >= 0) { sceKernelDeleteSema(v->av_sem); v->av_sem = -1; }
  free(v->found);
  v->found = NULL;
  lv_close(&v->lf);
  if (v->mem) { v->mem = 0; lv_vmem_give(); }
  return 1;
}

// ---- the system player, on a file that's still coming ----
// It doesn't wait for a download by itself: what it reads for would be behind what it plays, and it stands there with
// its clock going. So it's told to stand still before that, and to go on once there's enough, by the same rule as our
// own (ahead.h), from its index (Found)
static int64_t grow_pos(const LvVideo *v, int64_t ms);
static void ahead_said(LvVideo *v, int64_t t);
static int av_awaits(const LvVideo *v) { return v->av_shown && v->seek_to >= 0; }
static int av_away(const LvVideo *v) { return av_awaits(v) || v->av_job || v->pos_stale; } // (on its way elsewhere)
// (more of it is to come, and it can be said how much of it that is)
static int av_coming(const LvVideo *v) { const LvGrow *g = v->grow; return g && !lv_grow_over(g) && v->duration && g->total > 0 && g->have < g->total; }
// (the last picture it can start from at or before ms)
static int av_key(const Found *x, int64_t ms) {
  int lo = 0, hi = x->nkey;
  while (lo < hi) { const int m = (lo + hi) / 2; if (x->key[m].ms <= ms) lo = m + 1; else hi = m; }
  return lo ? lo - 1 : 0;
}
// Where in the file it starts from when it's sent to `to`, and *at: when that is. All from the key frame before is read
// first: to the very place when that's here, or soon, else to the key frame nearest (up to ten seconds of the video
// would have to come first)
static int64_t av_start(LvVideo *v, int64_t from, int64_t to, int64_t *at) {
  LvGrow *g = v->grow;
  const Found *x = v->found;
  *at = to;
  if (!x || !x->nkey) return grow_pos(v, to > 1000 ? to - 1000 : 0);
  const int k = av_key(x, to), next = k + 1 < x->nkey;
  const int64_t miss = lv_places_pos(&x->pl[0], to + 500) - g->reach(g, x->key[k].pos);
  if (to - x->key[k].ms < 700 || miss <= 0 || (g->speed > 0 && miss < g->speed / 2)) return x->key[k].pos;
  const int on = next && (to > from && x->key[k].ms <= from + 1000 ? 1 : to < from && x->key[k + 1].ms >= from - 1000 ? 0 : x->key[k + 1].ms - to < to - x->key[k].ms);
  *at = x->key[k + on].ms + 20; // (a little after it: rounded down, it'd be before it, and start from the one before that)
  return x->key[k + on].pos;
}
// (how long what's here lasts from where it plays, or is sent: the drawing thread's)
static void av_look(LvVideo *v, int64_t t) {
  LvGrow *g = v->grow;
  const Found *x = v->found;
  LvAhead *a = &v->ahead;
  const int64_t all = g->total, dur = (int64_t)v->duration, clock = v->av_job || v->pos_stale ? v->av_to : v->pos_ms;
  v->ahead_at = t;
  if (!x) { v->pl[0].n = 2; v->pl[0].pos[0] = v->pl[0].ms[0] = 0; v->pl[0].pos[1] = all; v->pl[0].ms[1] = (int32_t)dur; } // (evenly, then)
  // (it has read as far as it plays at the least. Round and round, it's at the start again while its end still plays)
  int64_t at[2] = {get64(&v->rd_at[0]), get64(&v->rd_at[1])}, least = x && x->nkey ? x->key[av_key(x, clock)].pos : grow_pos(v, clock > 1000 ? clock - 1000 : 0);
  if (at[0] < least) at[0] = least;
  if (x && x->two && at[1] < (least = lv_places_pos(&x->pl[1], clock))) at[1] = least;
  lv_ahead_look(a, g, x ? x->pl : v->pl, x && x->two, at, clock, dur, v->speed);
  // (it reads so many bytes at a time: the last of them, half here, are of no use to it yet)
  if (a->lead < a->left && a->need > 0) { a->lead -= v->av_piece * 1000LL / a->need; if (a->lead < 0) a->lead = 0; }
  ahead_said(v, t);
}
static void av_hold(LvVideo *v, int64_t t) {
  v->hold = HOLD_NET;
  v->hold_since = t;
  v->hold_spare = INT64_MIN;
  v->hold_pct = 0;
}
// (sent elsewhere, at once: what it reads there waits for the download, and it stands still till there's enough)
static void av_send(LvVideo *v, int64_t t) {
  LvGrow *g = av_coming(v) ? v->grow : NULL;
  if (!v->av_stands) { v->av_stands = 1; sceAvPlayerPause(v->h_av); }
  v->av_was = v->av_to = v->seek_to;
  if (!v->av_new) v->av_old = v->av_ts; // (the picture that's up)
  v->av_asked = t;
  v->seek_target = v->pos_ms; // (where it was: it may say so for a moment more)
  v->hold = HOLD_NONE;
  v->hold_again = 0;
  if (g) {
    const int64_t from = av_start(v, v->pos_ms, v->seek_to, &v->av_to);
    LOG("av: to %lld ms (asked for %lld), from %lld on\n", (long long)v->av_to, (long long)v->seek_to, (long long)from);
    v->av_job = 1; // (from here on nothing it reads counts)
    __sync_synchronize();
    put64(&v->av_left, get64(&v->rd_at[0])); put64(&v->av_from, from);
    put64(&v->rd_at[0], from); put64(&v->rd_at[1], v->found && v->found->two ? lv_places_pos(&v->found->pl[1], v->av_to) : from);
    av_hold(v, t);
    // (fetched from there now. And the read it's in the middle of, where it was, asks for its own again: it goes
    //  nowhere until it has that)
    g->jump(g, from);
    g->wake(g);
  }
  v->av_job = 1;
  __sync_synchronize();
  if (v->av_sem < 0 || sceKernelSignalSema(v->av_sem, 1) < 0) { sceAvPlayerJumpToTime(v->h_av, (uint64_t)v->av_to); v->av_job = 2; }
}
// What it's told, on each screen
static void av_step(LvVideo *v) {
  const int64_t t = now_us();
  const int coming = av_coming(v);
  // (ten seconds with all it asked for and not one picture: it never will. It was waited
  //  for without an end, its download long over)
  if (!v->av_shown) {
    if (!v->av_idle || v->starved || v->paused || flag_get(v->opening)) v->av_idle = t;
    if (!v->failed && t - v->av_idle > 10000000) { LOG("av: no picture comes\n"); v->failed = 1; }
  }
  if (!v->ready) return;
  if (v->av_job == 2) {
    __sync_synchronize();
    v->av_job = 0;
    if (v->seek_to == v->av_was) v->seek_to = -1; // (else it's been asked to go somewhere else meanwhile)
    v->pos_stale = v->av_new = 1;
    v->av_asked = t;
  }
  if (!v->av_job && (v->av_stands || (v->av_new && v->starved))) v->av_asked = t; // (what it needs isn't here yet: that's no time it had)
  if (coming && v->hold && t - v->ahead_at > 60000) av_look(v, t);
  if (v->av_job) {
    // (it doesn't come back, though what it's sent to is here: the read it's in the middle of waits for what doesn't
    //  come any more. Opened anew, it goes there)
    if (!v->failed && t - v->av_asked > 6000000 && v->grow && (!coming || lv_ahead_enough(&v->ahead))) { LOG("av: stuck\n"); v->failed = 1; }
    v->buffering = t - v->av_asked > 400000 || v->hold;
    return;
  }
  if (av_awaits(v)) { av_send(v, t); return; }
  const int64_t c = (int64_t)sceAvPlayerCurrentTime(v->h_av);
  if (!v->pos_stale || t - v->av_asked > 1500000 || llabs(c - v->av_to) < llabs(c - v->seek_target)) { v->pos_stale = 0; v->pos_ms = c; }
  if (v->av_new && t - v->av_asked > 1500000) v->av_new = 0;
  if (v->hold) {
    if (!coming || (v->ahead_at && v->av_shown && lv_ahead_enough(&v->ahead))) {
      LOG("av: goes on after %d ms, with %d ms here\n", (int)((t - v->hold_since) / 1000), (int)v->ahead.lead);
      v->hold = HOLD_NONE;
    } else if (v->ahead_at) {
      if (v->hold_spare == INT64_MIN && v->ahead.speed > 0) v->hold_spare = v->ahead.spare;
      const int pct = (int)(100 * lv_ahead_share(&v->ahead, v->hold_spare == INT64_MIN ? v->ahead.spare : v->hold_spare));
      if (pct > v->hold_pct) v->hold_pct = pct > 99 ? 99 : pct;
    }
  } else if (coming && v->av_shown && !v->paused) {
    if (t - v->ahead_at > 250000) av_look(v, t);
    if (v->ahead.lead < 400 && v->ahead.lead < v->ahead.left) { v->hold_again++; av_hold(v, t); LOG("av: run dry at %lld ms (%d times)\n", (long long)c, v->hold_again); }
  }
  v->buffering = v->hold != HOLD_NONE;
  // (its very first picture comes before it's ever told to stand still, and paused by hand it still shows the one it's
  //  been sent to: there's something to look at)
  const int stand = v->av_shown && ((v->paused && !v->av_new) || v->hold);
  if (stand != v->av_stands) { v->av_stands = stand; if (stand) sceAvPlayerPause(v->h_av); else sceAvPlayerResume(v->h_av); }
}
static vita2d_texture *av_frame(LvVideo *v) {
  SceAvPlayerFrameInfo f;
  av_step(v);
  // (taking a new frame gives the last one back to the player, which decodes into it: the GPU must
  //  be done drawing it first, or a later picture shows up where an earlier one was meant: frames
  //  jumping back and forth. lv_video_needs_gpu_sync() says so: main.c waits for that before each frame's drawing)
  // (a frame with no size, or an absurd one, is skipped: drawn, its scale would be infinite and the
  //  GPU would get NaN corners: garbage over the whole screen)
  if (v->ready && !v->av_job && sceAvPlayerIsActive(v->h_av) && sceAvPlayerGetVideoData(v->h_av, &f) && f.pData &&
      f.details.video.width >= 16 && f.details.video.height >= 16 && f.details.video.width <= 4096 && f.details.video.height <= 4096) {
    v->w = (int)f.details.video.width;
    v->h = (int)f.details.video.height;
    if (!v->av_shown) { v->av_shown = 1; if (v->seek_to <= 0) v->seek_to = -1; } // (else it's sent there next)
    sceGxmTextureInitLinear(&v->tex.gxm_tex, f.pData, SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1, v->w, v->h, 0);
    sceGxmTextureSetMinFilter(&v->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&v->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    v->has_frame = 1;
    // (one it had ready from before it was sent elsewhere isn't the new one: stopped, it would stay on that)
    { const int64_t on = (int64_t)f.timeStamp - v->av_old; if (on < -100 || on > 500 || llabs(v->av_to - v->av_old) < 700 || now_us() - v->av_asked > 700000) v->av_new = 0; }
    v->av_ts = (int64_t)f.timeStamp;
    v->av_pic_at = now_us();
  }
  // (told to go round and round, it stands still at its end all the same: sent to its start as that comes, or once it
  //  has stood there for a moment)
  if (v->loop && v->has_frame && !v->paused && !v->hold && !av_away(v) && v->duration > 800) {
    const int64_t left = (int64_t)v->duration - v->pos_ms;
    if (left < 60 || (left < 3000 && now_us() - v->av_pic_at > 400000)) { v->av_pic_at = now_us(); lv_video_seek(v, 0); }
  }
  if (v->has_frame) yuv_as(1, 0);
  return v->has_frame ? &v->tex : NULL;
}

// ======================= our own player =======================

static const AVRational MS = {1, 1000};
// The bytes at `pos` of a file still being downloaded, up to n: waited for until there are some (all:
// until all n are there, as the system player wants them). 0: past its end, or no more will come; -1: the
// wait given up (closing, or a seek asked for meanwhile, which is done first).
static int grow_read(LvVideo *v, uint8_t *buf, int64_t pos, int n, int all) {
  LvGrow *g = v->grow;
  int got = 0;
  for (;;) {
    const int over = lv_grow_over(g);
    __sync_synchronize(); // (the last bytes are here before it's said that they are)
    const int k = g->read(g, v->gfd, pos + got, buf + got, n - got);
    if (k < 0) { v->starved = 0; return -1; }
    got += k;
    if (got == n || (got && !all) || over || (g->total > 0 && pos + got >= g->total)) break;
    if (!v->run || g->stop || (v->quit ? *v->quit : flag_get(v->opening) && not_wanted) || (v->sw && v->seek_ver != v->seek_seen && !v->seek_by) || (v->seek_by && now_us() > v->seek_by)) { v->starved = 0; return -1; }
    if (k) continue;
    v->starved = 1;
    g->wait(g, pos + got, 500);
  }
  v->starved = 0;
  return got;
}
static int io_read(void *p, uint8_t *buf, int n) {
  LvVideo *v = p;
  // (a download still coming: what's there is enough to go on with, waited for only when there's
  //  nothing. Before, each read waited for a whole 64 KB, a third of a second on a slow connection)
  int got = v->grow ? grow_read(v, buf, v->io_pos, n, 0) : file_read(v, (uint64_t)v->io_pos, buf, (size_t)n, 1);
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
static int by_sound(const LvVideo *v) { return v->as >= 0 && v->speed == 100 && !v->snd_back; } // (else the wall clock)
static int64_t sw_clock_us(const LvVideo *v, int64_t t) {
  if (by_sound(v)) {
    // (between blocks of sound it moves on too, up to one block (and the screen it's asked for, which is
    //  the next): smooth, not in 21 ms steps)
    int64_t c = v->clock_us + (int64_t)(v->played * 1000000 / (uint64_t)v->per_s), pa = v->played_at;
    if (!v->paused && !v->hold && pa && v->played) { int64_t d = t - pa, most = v->dry ? 21333 : 38000; c += (d < 0 ? 0 : d > most ? most : d) * 48000 / v->per_s; }
    return c;
  }
  // (the wall clock: stopped where it was while paused or held (lv_video_pause, sw_hold_*), and on from
  //  there after. Before, it ran on through a pause and was only set back once the reader noticed, up
  //  to 40 ms later: frames skipped ahead, then the picture stood still)
  if (v->paused || v->hold) return v->clock_us;
  return v->clock_us + (int64_t)((double)(t - v->wall_start) * v->rate.now * 480 / v->per_s);
}
static int64_t sw_clock(const LvVideo *v) { return sw_clock_us(v, now_us()) / 1000; }
// (how late a picture for `ms` is, below 0 early; a second early while the clock stands still)
static int64_t sw_late(const LvVideo *v, int64_t ms) {
  return v->paused || v->hold || v->seek_to >= 0 ? -1000 : sw_clock(v) - ms;
}

// (how far ahead of its time a picture is, for whoever sees how the decoding goes: none at all while it can't go as fast as
//  it's asked to. The clock waits for the pictures then, so late they never are)
static double sw_lead(const LvVideo *v, int64_t late) { return v->speed != 100 && v->rate.now < v->speed * 0.97 ? 0 : (double)-late; }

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
// (a frame no one's using: not waiting to be shown, not shown, not one of the two shown before. At 4x
//  few are kept ready: pictures are left out there, and back at the usual speed those holes would be
//  what's shown for the next two seconds)
static int pic_free(const LvVideo *v) {
  if (v->speed >= 400 && v->pic_qn >= 6) return -1;
  for (int s = 0; s < v->npic; s++) {
    if (s == v->pic_front || s == v->pic_prev || s == v->pic_prev2 || s == v->pic_also[0] || s == v->pic_also[1] || s == v->pic_also[2]) continue;
    int used = 0;
    for (int k = 0; k < v->pic_qn && !used; k++) used = v->pic_q[k] == s;
    if (!used) return s;
  }
  return -1;
}
// (all of the file has gone into the H.264 hardware, which can still be asked for its last pictures)
static int avc_last(const LvVideo *v);
// The decoder's next packet, waited for (slot: and a free frame for its picture, taken with it).
// NULL: to look round again (closing, or a seek: v->vflush isn't `seen`; or, with a frame, the video's end: the H.264
// hardware still holds its last pictures). *cut: some were jumped over.
// *late: how late it is, ms. *more: how many are waiting behind it.
static AVPacket *vq_next(LvVideo *v, int seen, int *slot, int *cut, int64_t *late, int *more) {
  AVPacket *p = NULL;
  *cut = 0; *late = 0; *more = 0;
  pthread_mutex_lock(&v->mx);
  v->vbusy = 0;
  if (v->speed != 100 && !v->vq_n) pthread_cond_broadcast(&v->cv); // (the last of them: ring_put waits no longer)
  v->avc_left = INT64_MAX;
  for (int k = 0; k < v->avc_t.n; k++) if (v->avc_t.t[k] < v->avc_left) v->avc_left = v->avc_t.t[k];
  if (slot) *slot = -1;
  while (v->run && v->vflush == seen && !((v->vq_n || avc_last(v)) && (!slot || pic_free(v) >= 0))) pthread_cond_wait(&v->vcv, &v->mx);
  if (v->run && v->vflush == seen && !v->vq_n) { *slot = pic_free(v); v->vbusy = 1; }
  else if (v->run && v->vflush == seen) {
    if (sw_late(v, pkt_time(v->vq[v->vq_r], INT64_MAX)) > 10 * v->speed) *cut = vq_jump(v);
    p = vq_pop(v);
    *late = sw_late(v, pkt_time(p, INT64_MAX));
    *more = v->vq_n;
    v->vbusy = 1;
    if (pkt_time(p, INT64_MAX) < v->avc_left) v->avc_left = pkt_time(p, INT64_MAX);
    if (slot) *slot = pic_free(v);
    pthread_cond_broadcast(&v->vcv); // (room in the queue: the reader goes on)
  }
  pthread_mutex_unlock(&v->mx);
  return p;
}
// The H.264 hardware can say a picture is done while its last rows are still being written: then a mark near its
// end, put there before, is still to be seen (avc_decode). It's waited for here, where it's wanted, and not by the
// decoder, which goes on with the next one meanwhile.
#define AVC_MARK 0x01FE02FDu
static int avc_unwritten; // (how often one was waited for in vain, one after another: not looked for any more then)
static int avc_marked(const volatile uint32_t *m) { return m[0] == AVC_MARK && m[3] == AVC_MARK; }
static int pic_there(LvVideo *v, int s) {
  if (!v->pic_mark[s]) return 1;
  if (avc_marked(v->pic_mark[s])) {
    if (now_us() < v->pic_by[s]) return 0;
    avc_unwritten++;
  } else avc_unwritten = 0;
  v->pic_mark[s] = NULL;
  return 1;
}
// (a picture decoded into frame s, for `ms`: into the queue, where its time puts it, unless a seek came
//  meanwhile, or a later one has been shown: the picture never goes back. mark: it's still being written (pic_there))
static void pic_put(LvVideo *v, int seen, int s, int64_t ms, int landed, volatile uint32_t *mark) {
  pthread_mutex_lock(&v->mx);
  v->pic_mark[s] = mark; v->pic_by[s] = mark ? now_us() + 40000 : 0;
  if (v->vflush == seen && v->pic_qn < LV_PICS && ms > v->pic_last && ms < v->cut_at) {
    int k = v->pic_qn++;
    for (; k > 0 && v->pic_ms[v->pic_q[k - 1]] > ms; k--) v->pic_q[k] = v->pic_q[k - 1];
    v->pic_ms[s] = ms; v->pic_q[k] = s;
    if (landed) v->landed++;
  }
  pthread_mutex_unlock(&v->mx);
}
// How many of those waiting are next for sure. The H.264 hardware may hand a picture over before others that are
// shown ahead of it: those are still in its hands, or in the packets to come. (With no frame free the decoder
// can't go on, so they're all as sure as they'll get.) And it's all there, in its frame. Under v->mx
static int pics_sure(LvVideo *v) {
  if (!v->hw || !v->pic_qn) return v->pic_qn;
  int all = v->pic_qn, k = 0;
  if (pic_free(v) >= 0) {
    int64_t left = v->avc_left;
    int n = v->vq_n < 20 ? v->vq_n : 20; // (none is sent more than 16 after one shown later)
    for (int q = 0; q < n; q++) { const int64_t t = pkt_time(v->vq[(v->vq_r + q) % VQ_N], INT64_MAX); if (t < left) left = t; }
    if (n < 20 && !v->eof && v->vq_dts < left) left = v->vq_dts;
    for (all = 0; all < v->pic_qn && (v->pic_ms[v->pic_q[all]] <= left || v->pic_ms[v->pic_q[all]] <= v->avc_first); all++) { }
  }
  while (k < all && pic_there(v, v->pic_q[k])) k++;
  return k;
}

// ---- the sound ----
// (the reader's wanted elsewhere: a seek; the sound from where the pictures are; the end. Under v->mx)
static void aq_drop(LvVideo *v) { // (under v->mx)
  for (; v->aq_n > 0; v->aq_n--) { av_packet_free(&v->aq[v->aq_r]); v->aq_r = (v->aq_r + 1) % SQ_N; }
  v->aq_bytes = 0;
}
static int sw_called(const LvVideo *v) { return v->seek_to >= 0 || v->snd_back == 1 || v->cut; }
// (s NULL: silence)
static void ring_put(LvVideo *v, const int16_t *s, int frames) {
  pthread_mutex_lock(&v->mx);
  if (s) v->mute = 0;
  while (frames > 0) {
    // (twice as fast it's the clock that makes room, and that stands still while it waits for pictures: never waited for then.
    //  Nor with the last of the pictures shown: the next ones are for this thread to read, and each waited for the other. One
    //  picture stayed up for good, its sound and its download there)
    while (v->ring_n == v->ring_cap && v->run && (v->speed == 100 || (v->speed == 200 && !v->hold && (v->vq_n || v->pic_qn || v->vbusy))) && !sw_called(v)) pthread_cond_wait(&v->cv, &v->mx);
    if (!v->run || v->speed > 200 || sw_called(v) || v->ring_n == v->ring_cap) break;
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
  return swr_alloc_set_opts2(&v->swr, &stereo, AV_SAMPLE_FMT_S16, v->per_s, in, fmt, rate, 0, NULL) < 0 || swr_init(v->swr) < 0 ? -1 : 0;
}
// A packet of sound, decoded and put where its own time says. After a seek (and at the start: *tight)
// exactly there: it lands on the pictures' key frame, up to seconds before the place asked for, and the
// sound from there on, played at once, ran behind the picture by as much. Later on, a hole in the
// track is filled with silence: closed up, all the sound after it came that much too early.
// (round: how far on this round of a loop is, as the packet was read)
static void sw_sound(LvVideo *v, const AVPacket *pkt, int64_t round, AVFrame *af, int16_t *pcm, int *tight) {
  if (avcodec_send_packet(v->actx, pkt) != 0) return;
  while (avcodec_receive_frame(v->actx, af) == 0) {
    // (its rate or channels not what the file said: HE-AAC only shows its own in its first frame. Taken
    //  at the file's word it played at half the speed)
    const AVRational sample = {1, v->per_s};
    if (af->sample_rate != v->actx_rate || af->format != v->actx_fmt || af->ch_layout.nb_channels != v->actx_ch) {
      if (snd_setup(v, &af->ch_layout, af->format, af->sample_rate) != 0) continue;
      v->actx_rate = af->sample_rate; v->actx_fmt = af->format; v->actx_ch = af->ch_layout.nb_channels;
    }
    int n = swr_convert(v->swr, (uint8_t **)&pcm, 48000, (const uint8_t **)af->extended_data, af->nb_samples);
    if (n <= 0) continue;
    const int16_t *s = pcm;
    int64_t bt = af->best_effort_timestamp != AV_NOPTS_VALUE ? af->best_effort_timestamp : af->pts;
    if (bt != AV_NOPTS_VALUE) {
      int64_t at = av_rescale_q(bt, v->fmt->streams[v->as]->time_base, sample) + (round - v->t0) * v->per_s / 1000;
      pthread_mutex_lock(&v->mx);
      if (!v->ring_n && v->speed != 100) v->ring_end = at; // (nothing's here: it begins there)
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
// The sound of what's read while it's fast: kept, and decoded as there's room
// (faster, one that's further on than there's room for waits: silence was put in up to there, all the room it had, and what came after it lost)
static int aq_due(const LvVideo *v) {
  const int room = v->ring_cap - v->ring_n;
  if (!v->aq_n || v->speed > 200 || room < 16 * GRAIN) return 0;
  if (v->speed == 100 || !v->ring_n) return 1;
  const AVPacket *p = v->aq[v->aq_r];
  const int64_t t = pkt_time(p, AV_NOPTS_VALUE);
  if (t == AV_NOPTS_VALUE) return 1;
  const int64_t gap = av_rescale_q(t, v->fmt->streams[v->as]->time_base, (AVRational){1, v->per_s}) + (v->aq_round[v->aq_r] - v->t0) * v->per_s / 1000 - v->ring_end;
  return gap + 16 * GRAIN <= room || gap >= 30 * 48000;
}
static int aq_full(const LvVideo *v) { return v->aq_n >= SQ_N || v->aq_bytes >= SQ_BYTES; }
static void aq_feed(LvVideo *v, AVFrame *af, int16_t *pcm) {
  for (;;) {
    AVPacket *p = NULL; int64_t round = 0;
    pthread_mutex_lock(&v->mx);
    if (v->run && aq_due(v) && !sw_called(v)) {
      p = v->aq[v->aq_r]; round = v->aq_round[v->aq_r]; v->aq_tight = v->aq_new[v->aq_r];
      v->aq[v->aq_r] = NULL; v->aq_r = (v->aq_r + 1) % SQ_N; v->aq_n--; v->aq_bytes -= (size_t)p->size;
    }
    pthread_mutex_unlock(&v->mx);
    if (!p) return;
    if (v->aq_tight) avcodec_flush_buffers(v->actx);
    sw_sound(v, p, round, af, pcm, &v->aq_tight);
    av_packet_free(&p);
  }
}
// (no room for it: it waits, as the pictures do, for as long as there are some to show; else it's left out)
static void aq_put(LvVideo *v, AVPacket *pkt, int *tight, AVFrame *af, int16_t *pcm) {
  AVPacket *c = av_packet_alloc();
  if (c) av_packet_move_ref(c, pkt);
  pthread_mutex_lock(&v->mx);
  while (aq_full(v) && v->vq_n > 12 && v->run && !sw_called(v)) {
    if (aq_due(v)) { pthread_mutex_unlock(&v->mx); aq_feed(v, af, pcm); pthread_mutex_lock(&v->mx); continue; }
    pthread_cond_wait(&v->vcv, &v->mx);
  }
  if (c && !aq_full(v)) {
    const int k = (v->aq_r + v->aq_n++) % SQ_N;
    v->aq[k] = c; v->aq_round[k] = v->loop_at; v->aq_new[k] = (char)*tight; v->aq_bytes += (size_t)c->size;
    *tight = 0; c = NULL;
  }
  pthread_mutex_unlock(&v->mx);
  av_packet_free(&c);
}
// Twice as fast (or on the way back from there): the sound of what's shown now, at its own pitch (stretch.h). 1: a block of
// it is in out. Under v->mx
static int sw_fast_sound(LvVideo *v, int16_t *out) {
  // (a piece goes at the usual speed while the video goes twice as far: as much ahead of it at first as it's behind at the end)
  const int64_t want = sw_clock_us(v, now_us()) * v->per_s / 1000000 + (int64_t)(LV_ST_PIECE / 2 * (v->rate.now - 100) / 100), old = want - LV_ST_LOOK - LV_ST_PIECE - (v->ring_end - v->ring_n);
  if (old > 0 && v->ring_n) { // (what's gone by)
    const int n = old < v->ring_n ? (int)old : v->ring_n;
    v->ring_r = (v->ring_r + n) % v->ring_cap;
    v->ring_n -= n;
    pthread_cond_broadcast(&v->cv);
    if (v->aq_n) pthread_cond_broadcast(&v->vcv);
  }
  const LvSound in = {v->ring, v->ring_cap, v->ring_r, v->ring_n, v->ring_end - v->ring_n};
  return out && lv_stretch_block(&v->fast, &in, want, out);
}
// (the sound has run out and none is coming before more pictures are shown: its track is shorter, or
//  has a long hole, or the file keeps it far behind them. The clock goes on in silence then. It waited
//  for sound that only came once those pictures had been shown: the picture froze, for good)
static int sw_sound_over(LvVideo *v) {
  int left = v->vq_n || v->pic_qn || v->vbusy;
  if (v->aq_n) return 0; // (there's more of it here, about to be decoded)
  if (v->eof) return v->ring_n || left;
  if (!v->mute && vq_full(v) && v->pic_qn && v->pic_ms[v->pic_q[0]] > sw_clock(v)) v->mute = 1;
  return v->mute && left;
}

// ---- the clock held still ----
// (under v->mx)
static void sw_hold_begin(LvVideo *v, int kind) {
  if (!v->hold && !v->paused && !by_sound(v)) v->clock_us = sw_clock_us(v, now_us()); // (the wall clock: stopped where it is)
  v->hold = kind;
  v->hold_since = v->hold_moved = now_us();
  v->hold_ring = v->ring_n; v->hold_vq = v->vq_n; v->hold_qn = v->pic_qn;
  v->hold_have = v->grow ? v->grow->have : 0;
  v->hold_spare = INT64_MIN;
  v->hold_pct = 0;
}
static void sw_hold_end(LvVideo *v) {
  if (v->hold && !v->paused) v->wall_start = v->played_at = now_us(); // (on from where it stopped)
  v->hold = HOLD_NONE;
  v->buffering = 0;
}
// Where the times are in the file, from its index (the reader's): of the whole video, or, where its sound is
// far from its pictures in the file, of each by itself. An index of a part only (an MP4 in fragments, a WebM
// whose table of times hasn't been read yet) isn't enough.
static int64_t entry_ms(const LvVideo *v, const AVStream *st, const AVIndexEntry *e) { return av_rescale_q(e->timestamp, st->time_base, MS) - v->t0; }
static int places_of(LvVideo *v, AVStream *st, AVStream *with, LvPlaces *p, int64_t *apart) {
  const int n = avformat_index_get_entries_count(st), m = n < LV_PLACES ? n : LV_PLACES;
  int64_t far = 0;
  if (n < 2) return 0;
  for (int k = 0; k < m; k++) {
    const AVIndexEntry *e = avformat_index_get_entry(st, (int)((int64_t)(n - 1) * k / (m - 1)));
    if (!e) return 0;
    if (e->pos + e->size > far) far = e->pos + e->size;
    const int a = with ? av_index_search_timestamp(with, av_rescale_q(e->timestamp, st->time_base, with->time_base), AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY) : -1;
    const AVIndexEntry *w = a >= 0 ? avformat_index_get_entry(with, a) : NULL;
    if (w && llabs(w->pos - e->pos) > *apart) *apart = llabs(w->pos - e->pos);
    if (w && w->pos + w->size > far) far = w->pos + w->size;
    p->pos[k] = far;
    p->ms[k] = (int32_t)entry_ms(v, st, e);
  }
  if (p->ms[m - 1] < (int64_t)v->duration * 9 / 10) return 0;
  p->ms[m - 1] = (int32_t)v->duration; // (with the last of it here, it plays to its end)
  p->n = m;
  return 1;
}
// (0: it doesn't say; 1: p[0] is the whole video's; 2: its pictures' and its sound's, each by itself: there are more than a
//  few seconds of the file between a picture and its sound, so each is read, and fetched, by itself)
static int places_in(LvVideo *v, AVStream *st, AVStream *as, LvPlaces p[2]) {
  int64_t apart = 0, none = 0;
  if (v->grow && v->grow->at) { // (it comes in pieces: where each begins)
    LvGrow *g = v->grow;
    const int64_t dur = (int64_t)v->duration;
    if (!dur || g->total <= 0) return 0;
    for (int k = p->n = 0; k < LV_PLACES - 1; k++) {
      int64_t ms, pos = g->at(g, dur * k / (LV_PLACES - 1), &ms);
      if (!p->n || (pos > p->pos[p->n - 1] && ms > p->ms[p->n - 1])) { p->pos[p->n] = pos; p->ms[p->n++] = (int32_t)ms; }
    }
    p->pos[p->n] = g->total; p->ms[p->n++] = (int32_t)dur;
    return 1;
  }
  if (!v->duration || !places_of(v, st, as, &p[0], &apart)) return 0;
  return 1 + (apart > 2 << 20 && apart > lv_places_pos(&p[0], (int64_t)v->duration) / (int64_t)(v->duration / 4000 + 1) && places_of(v, st, NULL, &p[0], &none) && places_of(v, as, NULL, &p[1], &none));
}
static void grow_places(LvVideo *v) {
  AVStream *st = v->fmt->streams[v->vs], *as = v->as >= 0 ? v->fmt->streams[v->as] : NULL;
  LvPlaces *p = calloc(2, sizeof *p);
  if (!p) return;
  const int ok = places_in(v, st, as, p), two = ok == 2;
  pthread_mutex_lock(&v->mx);
  if (ok) {
    memcpy(v->pl, p, sizeof v->pl);
    v->two = two;
    v->placed = 1;
    if (two) for (int k = 0; k < 2; k++) { const AVIndexEntry *e = avformat_index_get_entry(k ? as : st, 0); v->rd_at[k] = e ? e->pos : 0; }
  }
  pthread_mutex_unlock(&v->mx);
  free(p);
  if (ok) LOG("sw: its index: %d places%s\n", v->pl[0].n, two ? ", the sound far from the pictures" : "");
}
// (how long what's here of a download lasts from where it plays: the download's told too. Under v->mx)
static void sw_look(LvVideo *v, int64_t t) {
  LvGrow *g = v->grow;
  LvAhead *a = &v->ahead;
  const int64_t dur = (int64_t)v->duration, all = g->total, at[2] = {v->two ? v->rd_at[0] : v->io_pos, v->rd_at[1]};
  v->ahead_at = t;
  if (!dur || all <= 0) *a = (LvAhead){.lead = by_sound(v) ? v->ring_n / 48 : (v->vq_n + v->pic_qn) * 33, .left = INT64_MAX}; // (how long it is isn't known: what's been read of it)
  else {
    if (!v->placed) { // (by what's been read of it: from there on evenly)
      LvPlaces *p = &v->pl[0];
      p->n = 1; p->pos[0] = p->ms[0] = 0;
      if (v->read_ms > 0 && v->read_ms < dur && v->io_pos > 0 && v->io_pos < all) { p->pos[1] = v->io_pos; p->ms[1] = (int32_t)v->read_ms; p->n = 2; }
      p->pos[p->n] = all; p->ms[p->n++] = (int32_t)dur;
    }
    lv_ahead_look(a, g, v->pl, v->two, at, sw_clock(v) - v->loop_at, dur, 100); // (faster, it slows down as this gets short: sw_rate)
  }
  ahead_said(v, t);
}
static void ahead_said(LvVideo *v, int64_t t) {
  LvGrow *g = v->grow;
  LvAhead *a = &v->ahead;
  a->again = v->hold_again;
  a->made = g->made;
  a->waited = v->hold ? (int)((t - v->hold_since) / 1000) : 0;
  g->lead = a->lead > 1000000000 ? 1000000000 : (int)a->lead;
  g->spare = a->spare > 1000000000 ? 1000000000 : a->spare < -1000000000 ? -1000000000 : (int)a->spare;
  g->later = a->later;
  g->need = a->need;
}
// The sound thread's, before each block, under v->mx: a hold begun when a download's caught up with,
// and ended once there's enough to go on with
static void sw_hold_check(LvVideo *v) {
  LvGrow *g = v->grow;
  int coming = g && !lv_grow_over(g) && !(g->total > 0 && g->have >= g->total), audio = by_sound(v) && !v->mute;
  int64_t t = now_us();
  if (coming && t - v->ahead_at > (v->hold ? 40000 : 250000)) sw_look(v, t);
  if (!v->hold) {
    // (nothing left to play, of its sound or of its pictures, and the reader waiting on the download: both
    //  stop together. The pictures stood still while the sound left was played, and were behind it after)
    const int no_sound = audio && v->ring_n < GRAIN, no_pics = !pics_sure(v) && !v->vq_n && !v->vbusy && (!audio || !v->pics_ms || sw_clock(v) - v->loop_at < v->pics_ms - 200);
    if (coming && v->starved && !v->paused && !v->eof && v->seek_to < 0 && (no_sound || no_pics)) {
      v->hold_again++;
      v->landed = v->pic_qn;
      sw_hold_begin(v, HOLD_NET);
      sw_look(v, t);
      LOG("sw: run dry at %lld ms (%d times), %d KB/s\n", (long long)sw_clock(v), v->hold_again, g->speed >> 10);
    }
    return;
  }
  if (v->hold == HOLD_SCRUB) { // (until the bar's let go of: lv_video_seek, or nothing heard of it any more)
    v->buffering = 0;
    if (t - v->scrub_at < 1500000) return;
    v->hold = coming ? HOLD_NET : HOLD_START;
    if (g) g->look = 0;
  }
  if (v->starved || v->paused || v->ring_n != v->hold_ring || v->vq_n != v->hold_vq || v->pic_qn != v->hold_qn || (coming && g->have != v->hold_have)) {
    v->hold_moved = t; v->hold_ring = v->ring_n; v->hold_vq = v->vq_n; v->hold_qn = v->pic_qn; v->hold_have = coming ? g->have : 0;
  }
  // (as much as there's room for, or all there is. The first picture, on the screen: a video opened in
  //  the background began with its sound, before anyone saw it; in software a few are ready, as the
  //  first, a key frame, takes as long as several. And some sound, unless there's none for a good while)
  int full = v->eof || vq_full(v) || (audio && v->ring_n >= v->ring_cap - GRAIN), idle = full && !v->vq_n && !v->vbusy;
  int picture = (v->landed >= (v->hw || v->npic < SHOWN + 3 ? 1 : v->npic < SHOWN + 6 ? 3 : 5) && v->pic_front >= 0 && !v->pos_stale) || idle, pics = v->vq_n + v->pic_qn, enough = full || !audio || v->ring_n >= 200 * 48;
  // (and enough of it here to go on with: ahead.h. While there isn't, it waits, however long nothing comes: the
  //  second or so there is would only be played to stop again)
  const int far = v->hold == HOLD_NET && coming && !lv_ahead_enough(&v->ahead);
  int over = (picture && enough && !far) || v->failed || (!far && t - v->hold_moved > (coming ? 3000000 : 2000000)) // (stuck: played as it is)
          || (v->hold == HOLD_START && t - v->hold_since > 4000000);
  if (over) {
    if (audio && v->ring_n < GRAIN && pics) v->mute = 1; // (pictures and no sound for them: in silence)
    if (g && v->hold == HOLD_NET) LOG("sw: goes on after %d ms, with %d ms here, %d KB/s of %d\n", (int)((t - v->hold_since) / 1000), (int)v->ahead.lead, g->speed >> 10, g->need >> 10);
    sw_hold_end(v);
    return;
  }
  v->buffering = (v->hold == HOLD_NET && coming) || t - v->hold_since > 400000;
  if (v->hold == HOLD_NET && coming) { // (how near that is, for the ring over the picture: it only ever goes up)
    if (v->hold_spare == INT64_MIN && v->ahead.speed > 0) v->hold_spare = v->ahead.spare;
    const int pct = (int)(100 * lv_ahead_share(&v->ahead, v->hold_spare == INT64_MIN ? v->ahead.spare : v->hold_spare));
    if (pct > v->hold_pct) v->hold_pct = pct > 99 ? 99 : pct;
  }
}
// (the sound fetched for where the pictures are (sw_sound_from): what they've gone past meanwhile is left out, and once
//  there's enough of it, it's the clock again, from this very moment on. Under v->mx)
static void sw_sound_joins(LvVideo *v) {
  const int64_t c = sw_clock_us(v, now_us()), at = c * v->per_s / 1000000, gone = at - (v->ring_end - v->ring_n);
  if (gone > 0 && v->ring_n) {
    const int n = gone < v->ring_n ? (int)gone : v->ring_n;
    v->ring_r = (v->ring_r + n) % v->ring_cap;
    v->ring_n -= n;
    pthread_cond_broadcast(&v->cv);
  }
  if (v->rate.now > 100 || (v->eof ? 0 : gone < 0 || v->ring_n < 200 * 48)) return;
  v->clock_us = c;
  v->played = 0;
  v->played_at = 0;
  v->clock_gen++;
  v->snd_back = 0;
}
static void *sw_sound_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 2); // (off the drawing thread's core)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO - 24); // (the sound first of all: it's the clock; a late block is a stutter)
  LvVideo *v = arg;
  // (there's one port of this kind: the player before may still be letting go of it. Not to be had, the
  //  music's: before, the video played without sound)
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  for (int t = 0; port < 0 && t < 50 && v->run; t++) { sceKernelDelayThread(10000); port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO); }
  if (port < 0 && v->run) { LOG("video: no sound port (%x)\n", port); port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO); }
  // (three blocks taken in turn: the port is still playing the block before while the next is handed
  //  over (sceAudioOutOutput returns once it's queued), and the one block written again at once, as
  //  before, could be heard half rewritten: crackle and stutter in the sound)
  int16_t *mem = memalign(64, 3 * GRAIN * 2 * sizeof(int16_t));
  int cur = 0, was = 0, last[2] = {0, 0};
  unsigned was_gen = 0;
  lv_quiet_look();
  if (!mem && port >= 0) { sceAudioOutReleasePort(port); port = -1; } // (no memory: the clock goes on, silent)
  if (port >= 0) { int lr[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, lr); }
  while (v->run) {
    int16_t *blk = mem ? mem + cur * GRAIN * 2 : NULL;
    int real = 0, n = 0, fast = 0;
    unsigned gen;
    pthread_mutex_lock(&v->mx);
    sw_hold_check(v);
    if (v->hold && v->speed == 200) pthread_cond_broadcast(&v->cv); // (ring_put waits no longer)
    if (v->snd_back == 2 && !v->paused && !v->hold) sw_sound_joins(v);
    if (!v->paused && !v->hold && by_sound(v)) {
      real = v->ring_n >= GRAIN || sw_sound_over(v);
      if (!real && !v->dry && v->played) v->st_under++; // (the sound ran dry while playing: a gap heard)
      v->dry = !real;
    } else {
      v->dry = 0;
      if (!v->paused && !v->hold && v->as >= 0 && v->speed <= 200 && v->snd_back != 1 && v->seek_to < 0) fast = sw_fast_sound(v, blk);
      if (fast) n = GRAIN;
    }
    if (real) lv_stretch_over(&v->fast, blk);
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
      // (the Vita turned all the way down: silence, or its amplifier lets some of it through as ticks)
      const int heard = n > 0 && !lv_quiet();
      if (!heard) memset(blk, 0, (size_t)n * 4);
      else if (v->volume != SCE_AUDIO_VOLUME_0DB) gain_into(blk, blk, n * 2, v->volume);
      // (where it stops or starts (a pause, a seek, a wait), faded from one to the other over 5 ms: no pops)
      if (heard != was || (heard && (real || fast) && gen != was_gen))
        for (int k = 0; k < 256; k++) for (int c = 0; c < 2; c++) blk[k * 2 + c] = (int16_t)((blk[k * 2 + c] * k + last[c] * (256 - k)) / 256);
      last[0] = blk[GRAIN * 2 - 2]; last[1] = blk[GRAIN * 2 - 1];
      was = heard; was_gen = gen;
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
  flag_set(v->snd_done, 1);
  return NULL;
}

static void sw_ask(LvVideo *v, int64_t ms, int fast);
static int seek_file(LvVideo *v, int64_t to) {
  // (a read cut short for this looked like the file's end: gone on from there only a little, it was still taken for that, and
  //  nothing more was read)
  v->io->eof_reached = 0; v->io->error = 0;
  // (one that comes in pieces: from the piece it's in on. Its file has no index, and looking for the time in it would
  //  wait for a piece here and a piece there)
  if (v->grow && v->grow->at) return av_seek_frame(v->fmt, -1, v->grow->at(v->grow, to, NULL), AVSEEK_FLAG_BYTE) >= 0;
  return av_seek_frame(v->fmt, -1, (to + v->t0) * 1000, AVSEEK_FLAG_BACKWARD) >= 0 || av_seek_frame(v->fmt, -1, (to + v->t0) * 1000, 0) >= 0;
}
// (from the times in its index, when each picture's decoded, to when it's shown: a little later in one with B-frames)
static int64_t shown_after(const AVStream *st) {
  const AVIndexEntry *e = avformat_index_get_entries_count(st) > 0 ? avformat_index_get_entry((AVStream *)st, 0) : NULL;
  const int64_t d = e && st->start_time != AV_NOPTS_VALUE ? st->start_time - e->timestamp : 0;
  return d > 0 && av_rescale_q(d, st->time_base, MS) < 1000 ? d : 0;
}
// Gone to where nothing's here yet, it starts at the key frame nearest to there, not at the very place:
// everything from the key frame before would have to come first, up to ten seconds of the video. -1: at the
// place itself (that's soon here, or there's no such key frame on that side of `from`)
static int64_t key_near(LvVideo *v, int64_t from, int64_t to) {
  LvGrow *g = v->grow;
  AVStream *st = v->fmt->streams[v->vs];
  const int64_t later = shown_after(st), at = av_rescale_q(to + v->t0, MS, st->time_base) - later;
  int64_t best = -1;
  if (!v->placed || !g || g->done) return -1;
  for (int k = 0; k < 2; k++) {
    const int i = av_index_search_timestamp(st, at, k ? 0 : AVSEEK_FLAG_BACKWARD);
    const AVIndexEntry *e = i >= 0 ? avformat_index_get_entry(st, i) : NULL;
    if (!e) continue;
    const int64_t ms = av_rescale_q(e->timestamp + later, st->time_base, MS) - v->t0;
    if (!k) { // (from the one before: how long would what's missing take?)
      const int64_t end = lv_places_pos(&v->pl[0], to), miss = end - g->reach(g, e->pos);
      if (to - ms < 700 || miss <= 0 || (g->speed > 0 && miss < g->speed / 2)) return -1;
    }
    if ((to > from && ms <= from + 1000) || (to < from && ms >= from - 1000)) continue; // (it was to go the other way)
    if (best < 0 || llabs(ms - to) < llabs(best - to)) best = ms;
  }
  return best;
}
// (where in the file it reads on from, sought to `ms`: the picture there, or the sound with it, whichever is
//  first. -1: its index doesn't say)
static int64_t place_of(LvVideo *v, int64_t ms) {
  int64_t pos = -1;
  if (v->grow && v->grow->at) return v->grow->at(v->grow, ms, NULL);
  for (int k = 0; k < (v->two || v->as < 0 ? 1 : 2); k++) {
    AVStream *st = v->fmt->streams[k ? v->as : v->vs];
    const int i = av_index_search_timestamp(st, av_rescale_q(ms + v->t0, MS, st->time_base), AVSEEK_FLAG_BACKWARD | (k ? AVSEEK_FLAG_ANY : 0));
    const AVIndexEntry *e = i >= 0 ? avformat_index_get_entry(st, i) : NULL;
    if (e && (pos < 0 || e->pos < pos)) pos = e->pos;
  }
  return pos;
}
// All of that for the system player (av_start, av_look): NULL, it says too little (a file in fragments)
static Found *found_in(LvVideo *v) {
  AVStream *st = NULL, *as = NULL;
  int keys = 0;
  const int sound = sound_of(v->fmt);
  for (unsigned k = 0; k < v->fmt->nb_streams; k++) {
    AVStream *s = v->fmt->streams[k];
    if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !st && !(s->disposition & AV_DISPOSITION_ATTACHED_PIC)) st = s;
    if (s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && (sound < 0 ? !as : (int)k == sound)) as = s;
  }
  const int n = st ? avformat_index_get_entries_count(st) : 0;
  if (n < 2) return NULL;
  if (!v->duration && st->duration > 0) v->duration = (uint64_t)av_rescale_q(st->duration, st->time_base, MS);
  for (int k = 0; k < n; k++) keys += (avformat_index_get_entry(st, k)->flags & AVINDEX_KEYFRAME) != 0;
  Found *x = calloc(1, sizeof *x + (size_t)keys * sizeof *x->key);
  const int ok = x ? places_in(v, st, as, x->pl) : 0;
  if (!ok) { free(x); return NULL; }
  x->two = ok == 2;
  x->ms = v->duration;
  x->first = INT64_MAX;
  const int64_t later = shown_after(st);
  for (int k = 0; k < n; k++) {
    const AVIndexEntry *e = avformat_index_get_entry(st, k), *w = NULL;
    if (e->pos < x->first) x->first = e->pos;
    if (e->pos + e->size > x->last) x->last = e->pos + e->size;
    if (!(e->flags & AVINDEX_KEYFRAME)) continue;
    if (as && !x->two) { const int a = av_index_search_timestamp(as, av_rescale_q(e->timestamp, st->time_base, as->time_base), AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY); if (a >= 0) w = avformat_index_get_entry(as, a); }
    x->key[x->nkey].pos = w && w->pos < e->pos ? w->pos : e->pos;
    x->key[x->nkey++].ms = (int32_t)(av_rescale_q(e->timestamp + later, st->time_base, MS) - v->t0);
  }
  for (int k = 0, m = as ? avformat_index_get_entries_count(as) : 0; k < 2 && m; k++) {
    const AVIndexEntry *e = avformat_index_get_entry(as, k ? m - 1 : 0);
    if (e->pos < x->first) x->first = e->pos;
    if (e->pos + e->size > x->last) x->last = e->pos + e->size;
  }
  LOG("av: its index: %d places it can start from, %d ms, bytes %lld to %lld%s\n", x->nkey, (int)x->ms, (long long)x->first, (long long)x->last, x->two ? ", the sound far from the pictures" : "");
  return x;
}
// (the seek asked for, on the reader's thread: 1 done. Where the file can't go there it plays on from
//  where it is: nothing that's waiting has been touched)
static int sw_seek_now(LvVideo *v) {
  LvGrow *g = v->grow;
  pthread_mutex_lock(&v->mx);
  int64_t to = v->seek_to, from = v->pos_ms;
  int fast = v->seek_fast;
  v->seek_seen = v->seek_ver;
  pthread_mutex_unlock(&v->mx);
  if (to < 0) return 0;
  if (g) {
    if (!fast) g->jump(g, -1);
    // (a file whose table of times is at its end, a WebM's: read at the first seek, or never. So that's
    //  fetched whatever's asked for meanwhile; where there's none it reads on and on: eight seconds at most)
    if (!v->placed && !g->done) { g->look = 0; v->seek_by = now_us() + 8000000; }
  }
  int ok = seek_file(v, to);
  v->seek_by = 0;
  if (g) {
    if (ok && !v->placed) grow_places(v);
    const int64_t key = ok && !fast ? key_near(v, from, to) : -1;
    if (key >= 0) { LOG("sw: to the key frame at %lld, not %lld\n", (long long)key, (long long)to); if (seek_file(v, key + 20)) to = key; else ok = seek_file(v, to); }
    if (!fast || !v->placed) g->jump(g, ok && v->placed ? place_of(v, to) : -1); // (fetched from there at once: asked for by the picture's place first, its sound's was a second request)
    g->look = fast;
  }
  if (ok && v->actx) avcodec_flush_buffers(v->actx);
  pthread_mutex_lock(&v->mx);
  if (ok) {
    aq_drop(v); lv_stretch_new(&v->fast);
    v->ring_n = 0;
    v->ring_r = 0;
    v->ring_end = to * v->per_s / 1000;
    v->mute = 0;
    v->played = 0;
    v->clock_us = to * 1000;
    v->wall_start = now_us();
    v->snd_back = 0;
    v->skip_pos = -1;
    v->cut = 0; v->cut_at = INT64_MAX;
    v->played_at = 0;
    v->clock_gen++;
    v->loop_at = 0;
    vq_drop(v, v->vq_n);
    v->pic_qn = 0;    // (the pictures decoded from before: none of them shown now)
    v->pic_last = INT64_MIN;
    v->pos_stale = 2; // (the position: where it went, until a picture from there is shown)
    v->seek_target = to;
    v->read_ms = 0;
    if (v->two) for (int k = 0; k < 2; k++) v->rd_at[k] = lv_places_pos(&v->pl[k], to);
    v->vfast = fast;
    v->landed = 0;
    v->vflush++;
    v->eof = 0; v->ended = 0;
    // (held until the first picture from there is decoded and some sound is in: both start together.
    //  Before, the sound went on at once while the picture was still being decoded up from its key frame)
    v->hold_again = 0;
    sw_hold_begin(v, fast ? HOLD_SCRUB : v->grow && !lv_grow_over(v->grow) ? HOLD_NET : HOLD_START);
  }
  if (v->seek_ver == v->seek_seen) v->seek_to = -1; // (another asked meanwhile: done next, not lost)
  pthread_cond_broadcast(&v->cv);
  pthread_cond_broadcast(&v->vcv);
  pthread_mutex_unlock(&v->mx);
  return ok;
}

// At its usual speed again after going faster: the sound from where the pictures are, on the reader's thread. Gone back to
// there in the file, and on from there: the pictures' packets that are here already are passed over (skip_pos). The
// round it's in, too: a short clip has been read several rounds ahead by then. 1 it's on its way
static int sw_sound_from(LvVideo *v) {
  pthread_mutex_lock(&v->mx);
  int64_t to = sw_clock(v), round = 0;
  if (v->loop_len > 0) round = to / v->loop_len * v->loop_len;
  if (round > v->loop_at) round = v->loop_at;
  const int64_t was = v->loop_at;
  pthread_mutex_unlock(&v->mx);
  const int ok = v->loop_len > 0 || was == 0 ? seek_file(v, to - round) : 0;
  if (ok && v->actx) avcodec_flush_buffers(v->actx);
  pthread_mutex_lock(&v->mx);
  if (v->seek_to < 0 && v->snd_back == 1) {
    if (ok) {
      v->skip_round = v->vq_round; v->skip_pos = v->vq_pos;
      v->loop_at = round;
      aq_drop(v);
      v->ring_n = v->ring_r = 0;
      v->ring_end = to * v->per_s / 1000;
      v->mute = 0;
      v->eof = 0;
      v->snd_back = 2;
    } else { v->snd_back = 0; sw_ask(v, v->pos_ms > 0 ? v->pos_ms : 0, 0); }
  }
  pthread_mutex_unlock(&v->mx);
  return ok;
}

// ---------- the frames ----------
// A frame as the GPU draws it: brightness and colour apart, as videos keep them (NV12), the GPU turning
// them into RGB as it draws; or RGBA. `pitch` and `rows` are the frame's, of which the picture is the
// top left w x h.
static void pic_view_set(LvVideo *v, int s, int nv12, int w, int h, int pitch, int rows) {
  SceGxmTexture *t = &v->pic_view[s].gxm_tex;
  memset(&v->pic_view[s], 0, sizeof v->pic_view[s]);
  if (nv12) sceGxmTextureInitLinear(t, v->pic[s], v->hd ? SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1 : SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0, (unsigned)pitch, (unsigned)rows, 0);
  else sceGxmTextureInitLinear(t, v->pic[s], SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, (unsigned)pitch, (unsigned)rows, 0);
  sceGxmTextureSetMinFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP); // (its left edge isn't mixed with what's past its right one)
  sceGxmTextureSetVAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
  v->pic_w[s] = w; v->pic_h[s] = h;
}
// (which colours its numbers stand for: as it says ("matrix_coefficients": 1 is BT.709, 2 nothing said),
//  else HD's from 1280 or 576 lines up, as other players take it)
static int is_hd(int matrix, int w, int h) {
  int across = w > h ? w : h, down = w > h ? h : w;
  if (matrix >= 4 && matrix <= 6) return 0; // (BT.601, by its several names)
  if (matrix == 1 || matrix == 7 || matrix == 9 || matrix == 10) return 1; // (and those nearest to BT.709)
  return across >= 1280 || down > 576;
}
// (the GPU turns them into RGB by one of two sets of its own, 0 for BT.601 and 1 for BT.709: told which
//  way it goes for the picture about to be drawn. The drawing thread's)
static void yuv_as(int hd, int full) {
  sceGxmSetYuvProfile(vita2d_get_context(), (unsigned)hd, hd ? (full ? SCE_GXM_YUV_PROFILE_BT709_FULL_RANGE : SCE_GXM_YUV_PROFILE_BT709_STANDARD) : (full ? SCE_GXM_YUV_PROFILE_BT601_FULL_RANGE : SCE_GXM_YUV_PROFILE_BT601_STANDARD));
}
int lv_video_pool_trim(void) { return lv_vmem_trim(); }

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
static void avc_stop(Avc *a) {
  if (a->dec) sceAvcdecDeleteDecoder(&a->ctl);
  if (a->lib) sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
  memset(a, 0, sizeof *a);
}
// The ways it's set up. As games do it: 1280 x 720 at most. The system's own programs have a way of their own, and what's
// inside them another, with the same arguments: there the same hardware takes 1080p as well (as other players for the
// Vita play it). Pictures the first turns down are tried on the others, in turn.
enum { AVC_WAYS = 3 };
static const struct { __typeof__(&sceVideodecInitLibrary) init; __typeof__(&sceAvcdecQueryDecoderMemSize) room; __typeof__(&sceAvcdecCreateDecoder) make; } AVC_WAY[AVC_WAYS] = {
  {sceVideodecInitLibrary, sceAvcdecQueryDecoderMemSize, sceAvcdecCreateDecoder},
  {avc_init_own, avc_room_own, avc_make_own},
  {avc_init_in, avc_room_in, avc_make_in},
};
#define AVC_MOST (1280 * 736) // (720p, either way round: bigger ones need more memory, and one of the other ways)
#define AVC_MOST_BIG (1920 * 1088)

// Video memory a big picture's decoder needs, asked for by the thread that opens the video: only the drawing thread can
// let go of what's in there (the app's janitor() looks at this each frame)
static volatile uint32_t room_wanted;
uint32_t lv_video_wants(void) { return room_wanted; }
void lv_video_made_room(void) { room_wanted = 0; }
static void room_ask(uint32_t need) {
  if (!need) return;
  room_wanted = need;
  for (int t = 0; t < 400 && room_wanted; t += 5) sceKernelDelayThread(5000);
  LOG("avc: %u MB of video memory asked for: %s\n", (unsigned)(need >> 20), room_wanted ? "no answer" : "done");
  room_wanted = 0;
}
// (the hardware started for pictures of w x h, each decoded from up to `refs` before it: 0 it is)
static int avc_start(Avc *a, int way, int w, int h, int refs, int places) {
  memset(a, 0, sizeof *a);
  a->way = way;
  sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC); // (what it says is let be: some answer with an error, and all works)
  // (the decode mode wiliwili's Vita decoder (in VitaMediaDeck's FFmpeg) sets before it starts)
  sceAvcdecSetDecodeMode(SCE_VIDEODEC_TYPE_HW_AVCDEC, 0x80);
  union { SceVideodecQueryInitInfoHwAvcdec is; uint32_t room[16]; } init;
  memset(&init, 0, sizeof init);
  init.is = (SceVideodecQueryInitInfoHwAvcdec){sizeof init.is, (uint32_t)w, (uint32_t)h, (uint32_t)refs, 1};
  int r = AVC_WAY[way].init(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init.is);
  if (r < 0) {
    // (still started by something that wasn't closed cleanly: ended, and started again once)
    sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
    r = AVC_WAY[way].init(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init.is);
    if (r < 0) { LOG("avc: not started for %dx%d, way %d (%x)\n", w, h, way, (unsigned)r); snprintf(chip_why, sizeof chip_why, "the chip didn't start: %X", (unsigned)r); return -1; }
  }
  a->lib = 1;
  a->q.is = (SceAvcdecQueryDecoderInfo){(uint32_t)w, (uint32_t)h, (uint32_t)refs};
  union { SceAvcdecDecoderInfo is; uint32_t room[16]; } di;
  memset(&di, 0, sizeof di);
  r = AVC_WAY[way].room(SCE_VIDEODEC_TYPE_HW_AVCDEC, &a->q.is, &di.is);
  if (r < 0 || !di.is.frameMemSize || di.is.frameMemSize > 64u << 20) { LOG("avc: no decoder for %dx%d, %d refs, way %d (%x, %u)\n", w, h, refs, way, (unsigned)r, (unsigned)di.is.frameMemSize); return -1; }
  uint32_t need = (di.is.frameMemSize + 0x3FFFF) & ~0x3FFFFu, got;
  if ((long)w * h > AVC_MOST) room_ask(lv_vmem_lacks(((need + 0xFFFFF) & ~0xFFFFFu) + 8 * (3u << 20)));
  if (!(a->ctl.frameBuf.pBuf = lv_vmem_decoder(need, places, &got))) { snprintf(chip_why, sizeof chip_why, "no %u MB for the chip", (unsigned)(need >> 20)); return -1; }
  a->ctl.frameBuf.size = need;
  r = AVC_WAY[way].make(SCE_VIDEODEC_TYPE_HW_AVCDEC, &a->ctl, &a->q.is);
  if (r < 0) { LOG("avc: decoder not made for %dx%d, %d refs, way %d (%x)\n", w, h, refs, way, (unsigned)r); snprintf(chip_why, sizeof chip_why, "the chip took no %dx%d: %X", w, h, (unsigned)r); return -1; }
  a->dec = 1;
  return 0;
}
// (a new decoder in the same place: nothing from before is in it)
static int avc_fresh(Avc *a) {
  if (a->dec) sceAvcdecDeleteDecoder(&a->ctl);
  a->dec = a->lib && AVC_WAY[a->way].make(SCE_VIDEODEC_TYPE_HW_AVCDEC, &a->ctl, &a->q.is) >= 0;
  return a->dec ? 0 : -1;
}
// (a packet to the hardware (none: what it still holds, asked for), and the picture that comes out, if one does:
//  1, 0 none, below 0 an error. *pts: the packet's time in, the picture's own out, 0xFFFFFFFF where the hardware
//  doesn't say. *mark: the picture is still being written (pic_there), NULL when it's all there; without `mark`
//  that's waited out here)
#define AVC_FULL ((int)0x8062000A) // (its own buffer has no room for the packet yet: that's no fault of the packet's)
static volatile int avc_slow; // (how often one was still being written)
static int avc_decode(Avc *a, const uint8_t *d, size_t n, uint32_t *pts, uint8_t *to, int nv12, int w16, int h16, volatile uint32_t **mark) {
  SceAvcdecAu au;
  memset(&au, 0, sizeof au);
  au.pts.upper = 0; au.pts.lower = *pts;
  au.dts.upper = au.dts.lower = 0xFFFFFFFF;
  au.es.pBuf = (void *)(uintptr_t)d; au.es.size = (uint32_t)n;
  SceAvcdecPicture pic;
  memset(&pic, 0, sizeof pic);
  pic.size = sizeof pic;
  pic.info.pts.upper = pic.info.pts.lower = 0xFFFFFFFF; // (none: left so if the hardware doesn't say)
  pic.frame.pixelType = nv12 ? SCE_AVCDEC_PIXELFORMAT_YUV420_PACKED_RASTER : SCE_AVCDEC_PIXELFORMAT_RGBA8888;
  pic.frame.framePitch = (uint32_t)w16;
  pic.frame.frameWidth = (uint32_t)w16;
  pic.frame.frameHeight = (uint32_t)h16;
  pic.frame.pPicture[0] = to;
  if (nv12) pic.frame.pPicture[1] = to + (size_t)w16 * (size_t)h16;
  SceAvcdecPicture *pp = &pic;
  SceAvcdecArrayPicture arr = {0, 1, &pp};
  // (in the last rows that are always part of the picture, up to fifteen are cut off, and in its middle)
  volatile uint32_t *m = (volatile uint32_t *)(void *)(nv12 ? to + (size_t)w16 * (size_t)(h16 + h16 / 2 - 9) + (w16 / 2 & ~15) : to + ((size_t)w16 * (size_t)(h16 - 17) + (size_t)(w16 / 2 & ~15)) * 4);
  if (mark) *mark = NULL;
  for (int k = 0; k < 4; k++) m[k] = AVC_MARK;
  int r = d ? sceAvcdecDecode(&a->ctl, &au, &arr) : avc_hand_over(&a->ctl, &arr);
  for (int t = 0; r == AVC_FULL && d && !arr.numOfOutput && t < 20; t++) { sceKernelDelayThread(1000); r = sceAvcdecDecode(&a->ctl, &au, &arr); }
  *pts = pic.info.pts.upper == 0 ? pic.info.pts.lower : 0xFFFFFFFF;
  if (r < 0 || !arr.numOfOutput) return r < 0 ? r : 0;
  if (avc_unwritten >= 3 || !avc_marked(m)) return 1;
  avc_slow++;
  if (mark) { *mark = m; return 1; }
  int t = 0;
  for (; t < 80 && avc_marked(m); t++) sceKernelDelayThread(500);
  if (t == 80) avc_unwritten++; else avc_unwritten = 0;
  return 1;
}
// How the hardware hands its pictures over. As NV12 a picture takes 1.5 bytes a pixel, as RGBA 4: that
// much less for the hardware to write and for the GPU to read 60 times a second, and room for twice as
// many decoded ahead. This app always had RGBA, in video memory. So that nothing rests on every Vita
// doing the other as well, the first H.264 video of a run finds out: a tiny picture of four colours
// (avc_four.h) is decoded, and looked at. In main memory in one piece, else in video memory; and where
// neither comes out right, RGBA as before.
static AvcAs avc_ways[AVC_WAYS];
static volatile int avc_way; // (the one last used)
typedef struct { const uint8_t *d; size_t first, all; int w, h; } AvcFour; // (that picture twice over, two key frames)
static const AvcFour AVC_FOURS[3] = {{avc_four, AVC_FOUR_1, sizeof avc_four, AVC_FOUR_W, AVC_FOUR_H}, {avc_wide, AVC_WIDE_1, sizeof avc_wide, 1920, 1088}, {avc_tall, AVC_TALL_1, sizeof avc_tall, 1088, 1920}};
static int avc_check_in(int way, const AvcFour *f, int place) {
  const int W = f->w, H = f->h, big = (long)W * H > AVC_MOST;
  uint8_t *to;
  Avc a = {0};
  int ok = 0;
  int tried = 0;
  if (lv_vmem_frames(&to, 1, 1, (uint32_t)(W * H * 3 / 2), place) == 1 && avc_start(&a, way, W, H, big ? 4 : 5, place) == 0
      && lv_vmem_frames(&to, 1, 1, (uint32_t)(W * H * 3 / 2), place) == 1) { // (once more: a big decoder may have had the first one's place)
    tried = 1;
    memset(to, 0, (size_t)(W * H * 3 / 2));
    // (the first out at once, or, at the latest, once the next key frame has gone in)
    for (int k = 0, r = 0; k < 6 && !ok && r == 0; k++) {
      uint32_t pts = (uint32_t)k * 33;
      r = avc_decode(&a, f->d + (k & 1 ? f->first : 0), k & 1 ? f->all - f->first : f->first, &pts, to, 1, W, H, NULL);
      if (r < 0) LOG("avc: %dx%d as NV12 (memory %d, way %d): error %x\n", W, H, place, way, (unsigned)r);
      if (r <= 0) continue;
      ok = 1;
      for (int q = 0; q < 4 * 9; q++) { // (nine places in each quarter: near its corners, its sides, its middle)
        int x = (q / 4 % 3) * (W / 4 - 10) + 8 + (q & 1) * (W / 2), y = (q / 12) * (H / 4 - 12) + 8 + (q >> 1 & 1) * (H / 2);
        const uint8_t *is = avc_four_is[q & 3], *c = to + W * H + y / 2 * W + (x & ~1);
        int off = abs(to[y * W + x] - is[0]), b = abs(c[0] - is[1]), d = abs(c[1] - is[2]);
        if (off > 12 || b > 12 || d > 12) { LOG("avc: %dx%d as NV12 (memory %d, way %d) at %d, %d: %d %d %d, not %d %d %d\n", W, H, place, way, x, y, to[y * W + x], c[0], c[1], is[0], is[1], is[2]); ok = 0; break; }
      }
      break;
    }
  }
  avc_stop(&a);
  return tried ? ok : -1;
}
// And in which order it hands them over, and with whose time: seventeen greys (avc_steps.h) go in as a video's
// pictures would, and each is known by how bright it is. (The app always took them to come in the order they're
// shown. On a Vita that hands each over as soon as it's decoded, every B-frame and the picture after it swapped
// places: ahead, back, and on, all the time.) Then, with the same greys, what becomes of those it still holds:
// at a key frame, when asked for them, when told to forget them. Those taken to come and lost, or the other way
// round, every picture after them has another's time: all was well up to the first skip, or the first cut
// (a key frame in the middle), and not from there on.
typedef struct { Avc a; AvcAs *as; uint8_t *to; int nv12, sent[2 * AVC_STEPS], ns, nth[2 * AVC_STEPS], n; uint32_t said[2 * AVC_STEPS]; } AvcTry;
static void try_got(AvcTry *t, uint32_t pts) {
  int is = t->to[(AVC_STEPS_H / 2 * AVC_STEPS_W + AVC_STEPS_W / 2) * (t->nv12 ? 1 : 4)];
  if (!t->nv12) is = is * 219 / 255 + 16; // (RGB's grey goes from 0 to 255)
  t->nth[t->n] = (is - AVC_STEPS_AT(0) + 5) / 11; t->said[t->n++] = pts;
}
// (the first `count` of them sent; gaps: without some that nothing else needs)
static int try_send(AvcTry *t, int count, int gaps) {
  const uint8_t *d = avc_steps;
  for (int k = 0; k < count; d += avc_steps_size[k++]) {
    const int nth = avc_steps_nth[k];
    if (gaps && (nth == 1 || nth == 3 || nth == 7 || nth == 9 || nth == 13)) continue;
    uint32_t pts = 100u * (uint32_t)nth;
    int r = avc_decode(&t->a, d, avc_steps_size[k], &pts, t->to, t->nv12, AVC_STEPS_W, AVC_STEPS_H, NULL);
    if (r < 0) { LOG("avc: the order: error %x\n", (unsigned)r); return -1; }
    t->sent[t->ns++] = nth;
    if (r) try_got(t, pts);
  }
  return 0;
}
static void try_rest(AvcTry *t) {
  for (int k = 0; k < AVC_STEPS && t->n < 2 * AVC_STEPS; k++) { // (until it says there are none: only then is it done)
    uint32_t pts = 0;
    if (avc_decode(&t->a, NULL, 0, &pts, t->to, t->nv12, AVC_STEPS_W, AVC_STEPS_H, NULL) <= 0) break;
    try_got(t, pts);
  }
}
static void try_anew(AvcTry *t, int fresh) { t->n = t->ns = 0; if (fresh) avc_fresh(&t->a); }
// (those out so far are the first of those sent, each when it should be. part: where another key frame went in)
static int try_right(const AvcTry *t, int part) {
  int want[2 * AVC_STEPS];
  memcpy(want, t->sent, sizeof want);
  for (int k = 1; t->as->shown && k < t->ns; k++) if (k != part) for (int j = k; j > (k > part ? part : 0) && want[j - 1] > want[j]; j--) { int x = want[j]; want[j] = want[j - 1]; want[j - 1] = x; }
  for (int k = 0; k < t->n; k++) if (t->nth[k] != want[k] || (t->as->how == AVC_OWN && t->said[k] != 100u * (uint32_t)want[k])) return 0;
  return 1;
}
// (1; 0: it couldn't be tried)
static int avc_order_in(int way, AvcAs *as, int place) {
  const int nv12 = as->nv12;
  AvcTry t = {.nv12 = nv12, .as = as};
  int held = 0, first[AVC_STEPS], tried = 0;
  as->how = AVC_UNSAID; as->shown = as->ends = as->clears = 0; as->over = as->gaps = 1;
  if (lv_vmem_frames(&t.to, 1, 1, AVC_STEPS_W * AVC_STEPS_H * (nv12 ? 3 : 8) / 2, place) == 1 && avc_start(&t.a, way, AVC_STEPS_W, AVC_STEPS_H, 5, place) == 0 && try_send(&t, AVC_STEPS, 0) == 0) {
    const int n = t.n;
    tried = 1;
    as->how = lv_avc_does(t.nth, t.said, n, avc_steps_nth, AVC_STEPS);
    as->shown = n > 0;
    for (int k = 1; k < n; k++) if (t.nth[k] <= t.nth[k - 1]) as->shown = 0;
#ifdef LV_DEBUG
    for (int k = 0; k < n; k++) LOG("avc: out %d: the %dth shown, its time %d\n", k, t.nth[k], (int)t.said[k]);
#endif
    if (as->how) {
      held = AVC_STEPS - n;
      memcpy(first, t.nth, sizeof first);
      try_rest(&t);
      as->ends = t.n == AVC_STEPS && try_right(&t, AVC_STEPS);
      // (on with it after that, and with some left out)
      try_anew(&t, !as->ends);
      int ok = try_send(&t, AVC_STEPS, 1) == 0 && t.n >= t.ns - held - 2;
      if (as->ends) try_rest(&t);
      ok = ok && try_right(&t, AVC_STEPS) && (!as->ends || t.n == t.ns);
      if (!ok && as->ends) {
        as->ends = 2;
        try_anew(&t, 1);
        ok = try_send(&t, AVC_STEPS, 1) == 0;
        try_rest(&t);
        ok = ok && t.n == t.ns && try_right(&t, AVC_STEPS);
      }
      as->gaps = ok;
      // (told to forget what it holds, in the middle: as new after it)
      try_anew(&t, 1);
      try_send(&t, 7, 0);
      ok = avc_throw_away(&t.a.ctl) >= 0;
      try_anew(&t, 0);
      ok = ok && try_send(&t, 9, 0) == 0 && t.n > 0 && t.n <= 9 && t.n >= 9 - held;
      for (int k = 0; k < t.n && ok; k++) ok = t.nth[k] == first[k] && (as->how != AVC_OWN || t.said[k] == 100u * (uint32_t)first[k]);
      as->clears = ok;
      if (!as->ends) { // (a key frame with some still in there: only matters where it can't be asked for them)
        try_anew(&t, 1);
        try_send(&t, 9, 0);
        as->over = try_send(&t, 9, 0) == 0 && t.n >= 18 - held && try_right(&t, 9);
      }
    }
  }
  as->held = held;
  avc_stop(&t.a);
  LOG("avc: way %d: as %s, %s; %d stay in there: %s when asked for, %s at a key frame, %s; %s\n", way, as->shown ? "shown" : "sent",
      (const char *[]){"no telling whose is whose", "each with its own time", "known by that", "known by that"}[as->how], held, (const char *[]){"not out", "out", "out, the end of it"}[as->ends],
      as->ends ? "asked for" : as->over ? "out" : "lost", as->clears ? "forgotten when told" : "a new decoder to forget them", as->gaps ? "some can be left out" : "none can be left out");
  return tried;
}
// (kept for as long as the app runs, and so only once it's sure. With no memory for it just then, or the chip in some state
//  that passes, nothing's found out: that was kept too, and one unlucky video had every later one play in the system's
//  player, at its own speed only. What it doesn't do it has to say three videos running)
static const AvcAs *avc_check(int way) {
  static unsigned char no[AVC_WAYS];
  AvcAs *as = &avc_ways[way];
  if (as->known) return as;
  as->nv12 = as->works = 1;
  const int one = avc_check_in(way, AVC_FOURS, LV_VM_PIECE), two = one > 0 ? 1 : avc_check_in(way, AVC_FOURS, LV_VM_VIDEO);
  int sure = one >= 0 && two >= 0;
  if (one > 0) as->places = LV_VM_PIECE | LV_VM_VIDEO;
  else if (two > 0) as->places = LV_VM_VIDEO;
  else { as->nv12 = 0; as->places = LV_VM_VIDEO; as->works = !way; } // (RGBA: only the first way, as this app always had it)
  if (as->works && !avc_order_in(way, as, as->places & LV_VM_PIECE ? LV_VM_PIECE : LV_VM_VIDEO)) sure = 0;
  if (one <= 0 && sure && ++no[way] < 3) sure = 0;
  if (sure) flag_set(as->known, 1);
  LOG("avc: way %d: pictures as %s, in %s\n", way, as->nv12 ? "NV12" : as->works ? "RGBA" : "nothing", as->places & LV_VM_PIECE ? "main memory in one piece" : "video memory");
  return as;
}
// The other two ways can't be tried out before the app is on somebody's Vita, so the first time each is tried there a
// note of it is on the card meanwhile: a letter for each, first for wide pictures and then for upright ones, '?'. Found
// like that when the app is started, it went down with it: 'x' from then on, and the way is let be. '+': it's
// been tried, and all went well, whatever came of it. (Settings > Video player switched there and back tries those with an x again.)
const char *lv_video_notes; // (the note's file: main.c)
static char avc_noted[AVC_WAYS * 2 + 1];
static volatile int avc_retry;
static int avc_note(int k, char is) {
  avc_noted[k] = is;
  if (!lv_video_notes) return 0;
  SceUID f = sceIoOpen(lv_video_notes, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f < 0) return -1;
  int ok = sceIoWrite(f, avc_noted, sizeof avc_noted - 1) == (int)sizeof avc_noted - 1;
  sceIoSyncByFd(f, 0); // (on the card, and not on its way there)
  sceIoClose(f);
  return ok ? 0 : -1;
}
static int avc_may(int k) {
  if (!avc_noted[0]) {
    memset(avc_noted, '-', sizeof avc_noted - 1);
    SceUID f = lv_video_notes ? sceIoOpen(lv_video_notes, SCE_O_RDONLY, 0) : -1;
    if (f >= 0) {
      char was[sizeof avc_noted] = "";
      if (sceIoRead(f, was, sizeof was - 1) == (int)sizeof was - 1) for (size_t i = 0; i < sizeof was - 1; i++) avc_noted[i] = was[i] == '?' || was[i] == 'x' ? 'x' : was[i] == '+' ? '+' : '-';
      sceIoClose(f);
    }
  }
  if (avc_retry) { avc_retry = 0; for (size_t i = 0; i < sizeof avc_noted - 1; i++) if (avc_noted[i] == 'x') avc_noted[i] = '-'; }
  return avc_noted[k] != 'x';
}
void lv_video_retry(void) { avc_retry = 1; }
// The hardware for this video's pictures, one of the ways there are: 0 it's ready. (1080p: only with memory for it,
// a decoder of some 20 MB beside its frames)
static signed char avc_right[AVC_WAYS * 2]; // (pictures of 1080p, this way: 1 they come out as they should, -1 they don't)
static int avc_by(LvVideo *v, int way, int big, int refs) {
  const int k = way + (v->avc_lh > v->avc_lw ? AVC_WAYS : 0);
  if (way) {
    if (!avc_may(k) || (avc_noted[k] != '+' && avc_note(k, '?') != 0)) return -1;
  }
  // (one that's turned down is turned down at once, before all there is to find out about a way that's new)
  int ok = 1;
  if (way && !avc_ways[way].known) { ok = avc_start(&v->avc, way, v->avc_lw, v->avc_lh, refs, LV_VM_PIECE | LV_VM_VIDEO) == 0; avc_stop(&v->avc); }
  const AvcAs *as = ok ? avc_check(way) : &avc_ways[way];
  ok = ok && as->works && (!big || as->nv12);
  if (ok && big) {
    if (!avc_right[k]) avc_right[k] = (signed char)((ok = avc_check_in(way, &AVC_FOURS[k < AVC_WAYS ? 1 : 2], as->places)) > 0 ? 1 : ok < 0 ? 0 : -1); // (0: there was no memory for it just then)
    ok = avc_right[k] > 0;
  }
  if (ok && (ok = avc_start(&v->avc, way, v->avc_lw, v->avc_lh, refs, as->places) == 0)) { v->chip = as; v->avc_refs = refs; avc_way = way; }
  else avc_stop(&v->avc);
  if (way && avc_noted[k] != '+') avc_note(k, '+');
  return ok ? 0 : -1;
}
// (the last video, for Settings: what it was, what decoded it, and how that went)
static char last_told[2][192];
static volatile int last_at;
const char *lv_video_chip(void) { return chip_why; }
const char *lv_video_told(void) { return last_told[flag_get(last_at)]; }
static void in_words(const LvVideo *v, char *to, size_t cap) {
  const AVCodecParameters *cp = v->fmt->streams[v->vs]->codecpar;
  const AVRational per = v->fmt->streams[v->vs]->avg_frame_rate;
  snprintf(to, cap, "%s %dx%d %.0f fps", cp->codec_id == AV_CODEC_ID_H264 ? "H.264" : avcodec_get_name(cp->codec_id), cp->width, cp->height, per.den > 0 ? (double)per.num / per.den : 0);
}
static void tell(const LvVideo *v) {
  if (!v->sw && v->has_frame) { snprintf(last_told[!last_at], sizeof *last_told, "%dx%d \u00b7 the system player%s%s%s", v->w, v->h, chip_why[0] ? " (" : "", chip_why, chip_why[0] ? ")" : ""); flag_set(last_at, !last_at); }
  if (v->pictures || !v->sw || !v->fmt || v->vs < 0 || !v->n_seen) return;
  char how[96], what[64];
  if (v->was[0]) snprintf(what, sizeof what, "%s", v->was); else in_words(v, what, sizeof what);
  if (v->hw) snprintf(how, sizeof how, "chip %d, %.1f ms each%s", v->avc.way + 1, lv_thin_all(&v->thin), v->thin.by ? ", every other one shown" : "");
  else snprintf(how, sizeof how, "%s, %.1f ms each%s%s", v->was[0] ? "made ready" : "software", v->soft_us / 1000.0, v->nolf ? ", eased" : "", v->thin.by ? ", every other one shown" : "");
  // (and how many times a second there was something new on the screen)
  char seen[32] = "";
  if (v->n_scr > 120) snprintf(seen, sizeof seen, " \u00b7 %.0f fps seen", 59.94 * v->n_new / v->n_scr);
  static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; // (two may be closing at once)
  pthread_mutex_lock(&mx);
  snprintf(last_told[!last_at], sizeof *last_told, "%s \u00b7 %s, %u of %u late%s", what, how, v->n_missed, v->n_seen + v->n_missed, seen);
  flag_set(last_at, !last_at);
  pthread_mutex_unlock(&mx);
}
const char *lv_video_order(void) {
  static char s[64];
  static const char *const WAY[2][4] = {{"as decoded, times unknown", "as decoded, own times", "as decoded, no times", "as decoded, no times"},
                                        {"in order, times unknown", "in order, own times", "in order, no times", "in order, no times"}};
  const AvcAs *as = &avc_ways[avc_way];
  if (!flag_get(as->known)) return "";
  snprintf(s, sizeof s, "%s (%d%d%d%d-%d)", WAY[as->shown][as->how], as->ends, as->clears, as->over, as->gaps, avc_slow < 1000 ? avc_slow : 999);
  return s;
}
// What a video may need of video memory: nothing, mostly
uint32_t lv_video_room(int sys) {
  if (sys) return 32u << 20; // (the system player's frames and decoder: always there)
  return lv_vmem_lacks(flag_get(avc_ways[0].known) && !avc_ways[0].nv12 ? 42u << 20 : 26u << 20);
}
// The level a video is said to have, in what each of its key frames starts with. More than 4.1, the highest the hardware's
// known for (1080p of 60 a second is 4.2), is said to be 4.1 where its pictures are no bigger, and made from no more of
// the ones before, than that has them: all there's more of is pictures a second, and that's seen to (LvThin)
// And less than its pictures and those it keeps need (720p said to be 2.1, as some sites' trailers are) is said to be what
// they do need: hardware that goes by the level has no room for them, and turns them down or shows none
static int avc_level_for(long mbs, long kept) {
  static const struct { int level; long most, room; } L[] = {{21, 792, 4752}, {22, 1620, 8100}, {31, 3600, 18000}, {32, 5120, 20480}, {40, 8192, 32768}};
  for (unsigned k = 0; k < sizeof L / sizeof *L; k++) if (mbs <= L[k].most && mbs * (kept > 0 ? kept : 1) <= L[k].room) return L[k].level;
  return 0;
}
static void avc_fit(LvVideo *v, int kept) {
  uint8_t *h = v->avc_hdr;
  const int need = avc_level_for((long)v->avc_w16 * v->avc_h16 / 256, kept);
  if (h && v->avc_hdr_n >= 9 && (h[4] & 0x1f) == 7 && h[7] >= 10 && h[7] < need && need > 21) {
    LOG("avc: level %d.%d said to be %d.%d\n", h[7] / 10, h[7] % 10, need / 10, need % 10);
    v->avc_level = h[7];
    h[7] = (uint8_t)need;
    return;
  }
  if (!h || v->avc_hdr_n < 9 || (h[4] & 0x1f) != 7 || h[7] <= 41 || (long)v->avc_refs * v->avc_w16 * v->avc_h16 / 256 > 32768) return;
  LOG("avc: level %d.%d said to be 4.1\n", h[7] / 10, h[7] % 10);
  v->avc_level = h[7];
  h[7] = 41;
}
static volatile int avc_box_bad; // (a tall one started for as a big one gave no picture)
// (-2: it never will, -1: not just now)
static int avc_open(LvVideo *v, const AVCodecParameters *cp) {
  LvH264Sps sps;
  int w = cp->width, h = cp->height, refs = 5, said = lv_h264_parse_extradata(cp->extradata, (size_t)cp->extradata_size, &sps) == 0;
  if (w <= 0 || h <= 0) return -1;
  v->avc_w16 = (w + 15) & ~15;
  v->avc_h16 = (h + 15) & ~15;
  if (said) {
    // (ten bits a colour, or colour at more than half the size: no Vita's hardware takes either)
    if (sps.bit_depth_luma != 8 || sps.bit_depth_chroma != 8 || sps.chroma_format_idc > 1) { LOG("avc: %d bits, colour %d\n", sps.bit_depth_luma, sps.chroma_format_idc); return -2; }
    v->avc_w16 = sps.coded_w; v->avc_h16 = sps.coded_h; // (as it's coded, whatever the file says of its size)
    if (w > sps.coded_w || h > sps.coded_h) { w = sps.width; h = sps.height; }
  }
  const long px = (long)v->avc_w16 * v->avc_h16;
  if (px > AVC_MOST_BIG || v->avc_w16 > 1920 || v->avc_h16 > 1920) { LOG("avc: %dx%d is too big\n", w, h); return -2; }
  const int big = px > AVC_MOST || v->avc_w16 > 1280 || v->avc_h16 > 1280;
  // (how many it has to keep to decode others from: as many as the video says, and in a big one, where each takes
  //  3 MB and more, no more than that)
  if (said) refs = big ? (sps.max_num_ref_frames > 0 ? sps.max_num_ref_frames : 1) : sps.max_num_ref_frames > refs ? sps.max_num_ref_frames : refs;
  if (refs > 16) refs = 16;
  if (avc_parse_extra(v, cp->extradata, cp->extradata_size) != 0) return -1;
  if (!chip_take(v)) return -1;
  int way = 0;
  v->avc_lw = v->avc_w16; v->avc_lh = v->avc_h16;
  while (way < AVC_WAYS && avc_by(v, way, big, refs) != 0) way++;
  // (taller than 720p is high: hardware that goes by that takes none of those. One that isn't higher than 1080p fits in
  //  what it's started for there)
  const int tall = !big && v->avc_h16 > 736;
  if (way == AVC_WAYS && tall && v->avc_h16 <= 1088 && !avc_box_bad && !v->pictures) {
    v->avc_lw = 1920; v->avc_lh = 1088;
    refs = said && sps.max_num_ref_frames > 0 ? sps.max_num_ref_frames : 1;
    for (way = 1; way < AVC_WAYS && avc_by(v, way, 1, refs) != 0; way++) ;
  }
  if (way == AVC_WAYS && !big && !tall && !v->pictures) { // (no memory for it just now, perhaps: asked for, and tried once more)
    room_ask(lv_vmem_lacks(42u << 20));
    for (way = 0; way < AVC_WAYS && avc_by(v, way, big, refs) != 0; way++) ;
  }
  // (a small one is played by the system's player then, which has the hardware too. That one gives no pictures: a card's
  //  moving preview is decoded without the hardware. And so are upright clips, 720 x 1280 and the like: the system's
  //  player stutters with those, and goes neither round nor faster)
  if (way == AVC_WAYS) return big || tall || v->pictures ? -2 : -1;
  avc_fit(v, said ? sps.max_num_ref_frames : 1);
  v->hd = is_hd(said && sps.matrix != 2 ? sps.matrix : (int)cp->color_space, w, h);
  v->full = (said && sps.full_range) || cp->color_range == AVCOL_RANGE_JPEG;
  // (RGBA: every frame as big as the biggest, so they fit the next video too)
  v->pic_cap = v->chip->nv12 ? (uint32_t)px * 3 / 2 : AVC_MOST * 4u;
  v->npic = lv_vmem_frames(v->pic, v->chip->nv12 ? 16 : 8, 6, v->pic_cap, v->chip->places); // (three are the screen's, and up to four wait for one shown before them: what's left is what a stretch of hard pictures can take)
  if (v->npic < SHOWN + 2) { LOG("avc: room for only %d frames\n", v->npic); snprintf(chip_why, sizeof chip_why, "room for only %d frames", v->npic); return -1; }
  for (int k = 0; k < v->npic; k++) pic_view_set(v, k, v->chip->nv12, w, h, v->avc_w16, v->avc_h16);
  v->hw = 1; chip_why[0] = 0;
  v->w = w; v->h = h;
  LOG("avc: %dx%d in hardware, way %d, %d refs, %d frames, nal %d, header %d bytes\n", w, h, way, refs, v->npic, v->avc_nal, v->avc_hdr_n);
  return 0;
}
// (the hardware started anew under a video that's playing: past a packet it can't get over, or a sleep, it
//  can refuse every one after it. The picture stood still then, its sound going on, until the video was
//  opened again)
static int avc_again(LvVideo *v) {
  LOG("avc: started again at %lld\n", (long long)v->pos_ms);
  const int way = v->avc.way;
  avc_stop(&v->avc);
  lv_avc_new(&v->avc_t, v->chip->how ? v->chip->how : v->avc_t.how); // (nothing from before is in there now)
  v->avc_fed = 0;
  return avc_start(&v->avc, way, v->avc_lw, v->avc_lh, v->avc_refs, v->chip->places);
}
// (it goes on from another place: whatever it still holds is let go of)
static int avc_clear(LvVideo *v) {
  if (!v->avc_fed) return 0;
  if (!(v->chip->clears && avc_throw_away(&v->avc.ctl) >= 0) && avc_fresh(&v->avc) != 0) return avc_again(v);
  lv_avc_new(&v->avc_t, v->chip->how ? v->chip->how : v->avc_t.how);
  v->avc_fed = 0;
  return 0;
}
static int avc_last(const LvVideo *v) { return v->hw && v->eof && !v->vq_n && v->chip->ends && v->avc_left != INT64_MAX; }
// (starts a coded video sequence: nothing after it looks back past it)
static int avc_idr(const uint8_t *d, int n, int nal) {
  if (!nal) { for (int at = 0; at + 3 < n; at++) if (!d[at] && !d[at + 1] && d[at + 2] == 1 && (d[at + 3] & 0x1f) >= 1 && (d[at + 3] & 0x1f) <= 5) return (d[at + 3] & 0x1f) == 5; return 0; }
  for (int at = 0; at + nal < n;) {
    uint32_t l = 0;
    for (int k = 0; k < nal; k++) l = l << 8 | d[at + k];
    at += nal;
    const int type = d[at] & 0x1f;
    if (type >= 1 && type <= 5) return type == 5;
    if (l == 0 || l > (uint32_t)(n - at)) return 0;
    at += (int)l;
  }
  return 0;
}
// Where the decoding is: seen: the seek it's on (v->vflush); from: where that went; there: one of its pictures is decoded;
// show_at: when those on the way to it are shown after all
// un: the times of those decoded for others' sake alone, and not shown (LV_UNSEEN)
typedef struct { int seen, there; int64_t from, show_at, un[16]; int nun; } AvcAt;
// (one is out, in frame `slot`, with `said` on it; mark: as avc_decode's)
static void avc_took(LvVideo *v, AvcAt *p, int slot, uint32_t said, volatile uint32_t *mark) {
  int64_t t = 0;
  if (!lv_avc_out(&v->avc_t, said, &t)) { v->st_stale++; return; } // (none of those sent)
  // (decoded on the way to where a seek went: not shown, unless it takes a while, and then only until it's there.
  //  The pictures don't all come in the order they're shown: one from before the place can follow one from after it)
  if (t >= p->from - 40) p->there = 1;
  else if (p->there || now_us() < p->show_at) return;
  for (int k = 0; k < p->nun; k++) if (p->un[k] == t) { p->un[k] = p->un[--p->nun]; return; }
  pic_put(v, p->seen, slot, t, t >= p->from - 40, mark);
}
// (all it still holds, handed over: before a key frame, and at the video's end. The frame that's free after it, -1:
//  it was waited for, and there's something else to do. next: the time of the packet in hand)
static int avc_rest(LvVideo *v, AvcAt *p, int slot, int64_t next) {
  for (int k = 0; k < 17 && slot >= 0; k++) {
    uint32_t said = 0;
    volatile uint32_t *mark;
    if (avc_decode(&v->avc, NULL, 0, &said, v->pic[slot], v->chip->nv12, v->avc_w16, v->avc_h16, &mark) <= 0) break;
    avc_took(v, p, slot, said, mark);
    pthread_mutex_lock(&v->mx);
    v->avc_left = next;
    for (int q = 0; q < v->avc_t.n; q++) if (v->avc_t.t[q] < v->avc_left) v->avc_left = v->avc_t.t[q];
    while (v->run && v->vflush == p->seen && (slot = pic_free(v)) < 0) pthread_cond_wait(&v->vcv, &v->mx);
    if (!v->run || v->vflush != p->seen) slot = -1;
    pthread_mutex_unlock(&v->mx);
  }
  lv_avc_new(&v->avc_t, v->chip->how);
  pthread_mutex_lock(&v->mx);
  v->avc_left = next;
  pthread_mutex_unlock(&v->mx);
  return slot;
}
// The H.264 hardware's thread: the next packet into a free frame, as long as there is one
// (how long a picture took the last video, us, and of how many blocks of 16 x 16 one was: what the next one starts by)
static int avc_last_us, avc_last_mb;
static void *avc_decode_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2); // (off the drawing thread's core)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO - 12); // (ahead of the drawing: frames ready before they're due)
  LvVideo *v = arg;
  int errors = 0, anew = 0, tries = 0; // (errors: packets in a row with no picture back, a refused one counted four times; anew: it waits for a key frame)
  int64_t first = INT64_MIN, last_in = 0, again_at = 0; // (first: the key frame a seek's decoded up from)
  AvcAt p = {.seen = v->vflush, .there = 1, .from = INT64_MIN + 40};
  int start = 1, any = 0, speed = v->speed;
  lv_avc_new(&v->avc_t, v->chip->how);
  const int mb = v->avc_w16 / 16 * (v->avc_h16 / 16);
  const AVRational per = v->fmt->streams[v->vs]->avg_frame_rate;
  const double step = per.den > 0 && per.num > 8LL * per.den && per.num < 130LL * per.den ? 1000.0 * per.den / per.num : 0;
  // (a big one: 1080p takes the hardware some 25 ms, as other players found, until it's known)
  const int known = avc_last_us && avc_last_mb * 2 >= mb;
  lv_thin_new(&v->thin, step, v->pictures ? 0 : known ? avc_last_us / 1000.0 * mb / avc_last_mb : mb > AVC_MOST / 256 ? mb * 3.1e-3 : 0);
  v->thin.supposed = !known;
  if (v->pictures && step > 0 && step < 21) v->thin.by = 1; // (sixty a second: every other one is plenty)
  while (v->run) {
    int slot, cut, more;
    int64_t late;
    AVPacket *pkt = vq_next(v, p.seen, &slot, &cut, &late, &more);
    if (!pkt) {
      pthread_mutex_lock(&v->mx);
      // (a seek: decoded from its key frame up to where it went, unseen at first; when that takes a
      //  while, and while the bar's dragged, seen)
      const int moved = v->vflush != p.seen, rest = !moved && v->run && slot >= 0;
      if (moved) p = (AvcAt){.seen = v->vflush, .from = v->pictures ? INT64_MIN + 40 : v->seek_target, .show_at = now_us() + (v->vfast ? 0 : SEEK_UNSEEN_US)};
      pthread_mutex_unlock(&v->mx);
      if (moved) { start = 1; lv_thin_jump(&v->thin); if (avc_clear(v) != 0) errors = 32; }
      if (rest) { avc_rest(v, &p, slot, INT64_MAX); if (v->chip->ends == 2 && avc_fresh(&v->avc) != 0) errors = 32; }
      continue;
    }
    int64_t pts = pkt_time(pkt, last_in + 33);
    last_in = pts;
    if (cut) { start = 1; p.nun = 0; lv_thin_jump(&v->thin); if (avc_clear(v) != 0) errors = 32; }
    if (v->speed != speed) { speed = v->speed; lv_thin_speed(&v->thin); }
    // (no times of their own in this file, only the order they're sent in: whoever shows them in the right order says)
    if (pkt->pts == AV_NOPTS_VALUE && v->chip->shown && v->avc_t.how == AVC_OWN) v->avc_t.how = AVC_SHOWN;
    if (errors >= 32 && v->pic_front >= 0 && now_us() >= again_at) { // (none has more than 16 on their way at once)
      again_at = now_us() + 1000000;
      anew = 1;
      if (avc_again(v) == 0) errors = tries = 0;
      else if (++tries == 5) v->failed = 1; // (the screen goes on in the system player)
    }
    if (anew && (tries || !(pkt->flags & AV_PKT_FLAG_KEY))) { av_packet_free(&pkt); continue; }
    anew = 0;
    // (the ones shown before the key frame it starts from, and sent after it, are made from pictures that never were)
    if (start) { start = 0; first = pkt->flags & AV_PKT_FLAG_KEY && pkt->pts != AV_NOPTS_VALUE ? pts : INT64_MIN; pthread_mutex_lock(&v->mx); v->avc_first = first; pthread_mutex_unlock(&v->mx); }
    if (pts < first) { av_packet_free(&pkt); continue; }
    // (a picture nothing else needs isn't decoded at all where it's too late to be shown: after a seek, before where it
    //  went; at 4x, where the screen skips most anyway; and while the decoding's behind, to catch up. And every other
    //  one, where there are more than the hardware has the time for: pace.h)
    const int spare = v->chip->gaps && lv_avc_spare(pkt->data, pkt->size, v->avc_nal);
    if (!v->pictures) lv_thin_look(&v->thin, now_us(), pts, speed, sw_lead(v, late), more > 0);
    const int what = lv_thin_came(&v->thin, pts, spare);
    if (spare && (what == LV_LEAVE_OUT || pts < p.from - 40 || speed >= 400 || late > 50)) {
      av_packet_free(&pkt);
      v->st_nonref++;
      continue;
    }
    // (a key frame: whatever is still in there comes out before it goes in, and it starts with none)
    if (v->avc_t.n && (v->chip->ends || !v->chip->over) && avc_idr(pkt->data, pkt->size, v->avc_nal)) {
      if (v->chip->ends && (slot = avc_rest(v, &p, slot, pts)) < 0) { av_packet_free(&pkt); continue; }
      if (v->chip->ends != 1 && avc_fresh(&v->avc) != 0) errors = 32;
      lv_avc_new(&v->avc_t, v->chip->how);
      p.nun = 0;
    }
    const int64_t began = now_us();
    size_t n = avc_annexb(v, pkt);
    av_packet_free(&pkt);
    if (!n) continue;
    lv_avc_sent(&v->avc_t, pts);
    if (what == LV_UNSEEN) { if (p.nun == 16) memmove(p.un, p.un + 1, (size_t)--p.nun * sizeof *p.un); p.un[p.nun++] = pts; }
    v->avc_fed = 1;
    volatile uint32_t *mark;
    uint32_t got = (uint32_t)(pts < 0 ? 0 : pts);
    int r = avc_decode(&v->avc, v->avc_buf, n, &got, v->pic[slot], v->chip->nv12, v->avc_w16, v->avc_h16, &mark);
    if (r < 0 && !any && v->avc_level && avc_fresh(&v->avc) == 0) { // (the level it was said to have, perhaps: as it was, then)
      LOG("avc: level %d.%d after all (%x)\n", v->avc_level / 10, v->avc_level % 10, (unsigned)r);
      v->avc_hdr[7] = v->avc_buf[7] = (uint8_t)v->avc_level; v->avc_level = 0;
      got = (uint32_t)(pts < 0 ? 0 : pts);
      r = avc_decode(&v->avc, v->avc_buf, n, &got, v->pic[slot], v->chip->nv12, v->avc_w16, v->avc_h16, &mark);
    }
    // (sixty pictures sent, two seconds or so, and not one back: given up on; the screen reopens it in
    //  the system player: lv_video_failed)
    if (r < 0) { LOG("avc: decode error %x at %lld\n", (unsigned)r, (long long)pts); lv_avc_refused(&v->avc_t); }
    else lv_thin_took(&v->thin, spare, (double)(now_us() - began) / 1000);
    errors = r > 0 ? 0 : errors + (r < 0 ? 4 : 1);
    if (r > 0) { any = 1; avc_took(v, &p, slot, got, mark); continue; }
    pthread_mutex_lock(&v->mx);
    if (errors >= 60 && v->pic_front < 0 && !v->pic_qn) { v->failed = 1; if (v->avc_lh != v->avc_h16) avc_box_bad = 1; }
    pthread_mutex_unlock(&v->mx);
  }
  if (!v->pictures && v->thin.nt[0] + v->thin.nt[1] >= 48) { avc_last_us = (int)(lv_thin_all(&v->thin) * 1000); avc_last_mb = mb; }
  flag_set(v->vdec_done, 1);
  return NULL;
}

// ---------- in software ----------
// VP9, VP8, AV1, HEVC, MPEG-4 and the rest, by FFmpeg: DECODERS pictures at a time, each on a thread of its own
// (threads.c), as one core of the Vita's isn't enough for most of them: a VP9 picture of 480p takes one
// about 35 ms, one of 720p 75, and 30 a second leave 33.

static int full_range(const AVFrame *f) {
  return f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P || f->format == AV_PIX_FMT_YUVJ422P || f->format == AV_PIX_FMT_YUVJ444P || f->format == AV_PIX_FMT_YUVJ440P;
}
// A decoded picture into frame s, as the GPU draws it (NV12): as it is; or, where it's twice the size the screen shows it
// in, halved (4K: twice) on the way (less.h). One of a kind that isn't read there, or that's bigger than the file said
// and than a frame holds: by FFmpeg's own scaler, to fit
static int soft_draw(LvVideo *v, int s, const AVFrame *f) {
  const int w = f->width, h = f->height;
  if (w < 2 || h < 2) return -1;
#define FRAME(w_, h_) ((size_t)(((w_) + 15) & ~15) * (size_t)(((h_) + 15) & ~15) * 3 / 2)
  LvPlanes of;
  int ow = 0, oh = 0, by = lv_less_by(w, h), less = lv_ready_planes(f, &of);
  for (; less; by++) {
    lv_less_size(&of, w, h, by, &ow, &oh);
    if (by > 2 || !lv_less_can(&of, by) || ow < 2 || oh < 2 || ow > 2048) less = 0;
    else if (FRAME(ow, oh) <= v->pic_cap) break;
  }
  if (!less) {
    double k = fmin(1, sqrt((double)v->pic_cap / (double)FRAME(w, h)));
    do { ow = (int)(w * k) & ~1; oh = (int)(h * k) & ~1; k *= 0.98; } while (ow >= 2 && oh >= 2 && FRAME(ow, oh) > v->pic_cap);
    if (ow < 2 || oh < 2) return -1;
  }
  const int pitch = (ow + 15) & ~15, rows = (oh + 15) & ~15; // (as the H.264 hardware's are)
  uint8_t *y = v->pic[s], *c = y + (size_t)pitch * (size_t)rows;
  int rgb = 0;
  if (less) lv_less(y, c, pitch, rows, ow, oh, &of, by);
  else {
    if (!v->sws || v->sws_w != w || v->sws_h != h || v->sws_fmt != f->format || v->sws_ow != ow || v->sws_oh != oh) {
      if (v->sws) sws_freeContext(v->sws);
      v->sws = sws_getContext(w, h, f->format, ow, oh, AV_PIX_FMT_NV12, SWS_FAST_BILINEAR, NULL, NULL, NULL);
      v->sws_w = w; v->sws_h = h; v->sws_fmt = f->format; v->sws_ow = ow; v->sws_oh = oh;
    }
    if (!v->sws) return -1;
    uint8_t *dst[2] = {y, c};
    int dst_stride[2] = {pitch, pitch};
    sws_scale(v->sws, (const uint8_t *const *)f->data, f->linesize, 0, h, dst, dst_stride);
    if (rows > oh) { memcpy(y + oh * pitch, y + (oh - 1) * pitch, (size_t)pitch); if (rows / 2 > (oh + 1) / 2) memcpy(c + (oh + 1) / 2 * pitch, c + ((oh + 1) / 2 - 1) * pitch, (size_t)pitch); }
    const AVPixFmtDescriptor *p = av_pix_fmt_desc_get(f->format);
    rgb = p && p->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL);
  }
  // (what its colours are goes by the size it has in its file, where nothing says it. Made from red, green and blue: as FFmpeg makes them)
  v->hd = !rgb && is_hd((int)f->colorspace, v->w > w ? v->w : w, v->h > h ? v->h : h);
  v->full = !rgb && full_range(f);
  pic_view_set(v, s, 1, ow, oh, pitch, rows);
  return 0;
}
typedef struct {
  int seen;               // (the flush it's from)
  int64_t until, show_at; // (after a seek: where it went, and from when the pictures on the way are shown)
  int64_t out;            // (the last picture out of the decoder, -1 none since; ms)
  int step;               // (from one picture to the next, ms)
  int64_t waited;         // (for a free frame, this time round; us)
  int64_t un[32]; int nun; // (those decoded only for the others, their times: LV_UNSEEN)
} SoftAt;
// A picture out of the decoder: into a free frame, waited for, and the queue
static void soft_picture(LvVideo *v, SoftAt *at, int64_t ms) {
  if (at->out >= 0 && ms > at->out && ms < at->out + 250) at->step = (at->step * 3 + (int)(ms - at->out) + 2) / 4;
  at->out = ms;
  for (int k = 0; k < at->nun; k++) if (at->un[k] == ms) { at->un[k] = at->un[--at->nun]; return; }
  if (at->until >= 0 && ms >= at->until - 40) at->until = -1;
  if (at->until >= 0 && now_us() < at->show_at) return;
  int s = -1;
  int64_t t = now_us();
  pthread_mutex_lock(&v->mx);
  while (v->run && v->vflush == at->seen && (s = pic_free(v)) < 0) {
    if (v->grow && !v->pictures) v->grow->ease = 0; // (every frame full: there's time to spare)
    pthread_cond_wait(&v->vcv, &v->mx);
  }
  pthread_mutex_unlock(&v->mx);
  at->waited += now_us() - t;
  if (s < 0 || !v->run || v->vflush != at->seen) return;
  if (v->pictures) {
    v->pic_w[s] = v->vframe->width; v->pic_h[s] = v->vframe->height;
    av_frame_unref(v->held[s]);
    av_frame_move_ref(v->held[s], v->vframe);
    pic_put(v, at->seen, s, ms, 1, NULL);
  } else if (soft_draw(v, s, v->vframe) == 0) pic_put(v, at->seen, s, ms, at->until < 0, NULL);
}
// Whether the smoothing of the blocks' edges is left out: only when the decoding is too slow for the
// video, and then before a picture comes late, until there's a lead
// again. (An eighth of a VP9's, a third of a VP8's.) A little blockier meanwhile, against a picture that
// stutters.
//   lead: how long until the next picture out of the decoder is due, ms; cost: what one takes, us
static int soft_rough(const LvVideo *v, int64_t lead, int step, int64_t cost) {
  int most = (v->npic - SHOWN) * step, low = most / 4 < 100 ? most / 4 : 100, high = most * 2 / 3 < 300 ? most * 2 / 3 : 300;
  return v->nolf ? lead < high : lead < low && cost * v->speed > step * 80000;
}
// Its thread: packets to the decoders, ahead of the screen as the hardware's are, and their pictures
// into frames
static void *soft_decode_main(void *arg) {
  // (either of the two other cores, ahead of the decoders it feeds)
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO - 4);
  LvVideo *v = arg;
  if (v->pictures) sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO + 9);
  const AVStream *st = v->fmt->streams[v->vs];
  const AVRational per = st->avg_frame_rate;
  const double step = per.den > 0 && per.num > 8LL * per.den && per.num < 130LL * per.den ? 1000.0 * per.den / per.num : 0;
  const double px = (double)st->codecpar->width * st->codecpar->height;
  const int big = v->pictures || lv_less_by(st->codecpar->width, st->codecpar->height); // (seen at half its size or less: nobody misses the smoothing of its edges, a third of the work)
  SoftAt at = {.seen = v->vflush, .until = -1, .out = -1, .step = step > 0 ? (int)(step + 0.5) : 33};
  int64_t last = 0, cost = 0;
  int busy = 0, speed = v->speed, over = 0; // (so many pictures since it last waited for something)
  LvSpare spares;
  lv_ready_spares(&spares, st->codecpar);
  const double ease = lv_ready_eased(st->codecpar);
  lv_thin_new(&v->thin, step, 0);
  if (v->pictures && step > 0 && (step < 21 || px / step > 45e3)) v->thin.by = 1; // (sixty a second, or big ones: every other one is plenty)
  while (v->run) {
    int cut, more;
    int64_t late, asked = now_us();
    AVPacket *pkt = vq_next(v, at.seen, NULL, &cut, &late, &more);
    if (now_us() - asked > 3000) busy = 0;
    if (!pkt || cut) {
      avcodec_flush_buffers(v->vctx);
      lv_thin_jump(&v->thin);
      at.nun = busy = 0;
      if (!pkt) {
        pthread_mutex_lock(&v->mx);
        if (v->vflush != at.seen) at = (SoftAt){.seen = v->vflush, .until = v->pictures ? -1 : v->seek_target, .show_at = now_us() + (v->vfast ? 0 : SEEK_UNSEEN_US), .out = -1, .step = at.step};
        pthread_mutex_unlock(&v->mx);
        continue;
      }
      at.out = -1;
    }
    if (over) { avcodec_flush_buffers(v->vctx); over = 0; } // (it goes on after its end)
    const int64_t t = pkt_time(pkt, last + at.step), began = now_us();
    const int end = over = pkt->stream_index < 0; // (the end's own packet (sw_read_main): the decoder's last pictures come out)
    last = t;
    if (v->speed != speed) { speed = v->speed; lv_thin_speed(&v->thin); }
    pthread_mutex_lock(&v->mx);
    // (as several are decoded at a time, the picture that comes out next is one sent a few before this)
    if (at.out >= 0) late = sw_late(v, at.out + at.step);
    // (a download beside it takes the processor too, decrypting, and goes ahead of the decoders: asked to
    //  come slower from when few pictures are ready until all are again, as long as what's there lasts)
    if (v->grow && !v->pictures && (v->grow->ease || v->pic_qn < (v->npic - SHOWN) / 2)) v->grow->ease = !v->grow->done && v->ahead.lead > 6000;
    pthread_mutex_unlock(&v->mx);
    at.waited = 0;
    // (pictures nothing else is decoded from (B-frames) left undecoded while it's behind, or before
    //  where a seek went, or at 4x; all decoded again once it has caught up)
    if (at.until >= 0 ? t < at.until - 40 : late > 80 || v->speed >= 400) v->vctx->skip_frame = AVDISCARD_NONREF;
    else if (late <= 0) v->vctx->skip_frame = AVDISCARD_DEFAULT;
    const int nolf = at.until < 0 && !v->weighing && soft_rough(v, -late, at.step, cost);
    if (nolf != v->nolf) {
      v->nolf = nolf;
      v->vctx->skip_loop_filter = nolf || big ? AVDISCARD_ALL : AVDISCARD_DEFAULT;
      LOG("sw: the edges' smoothing %s at %lld (%d us a picture, %d ms of a lead)\n", nolf ? "off" : "on", (long long)t, (int)cost, (int)-late);
    }
    // (and where that isn't enough, every other picture, evenly: pace.h)
    const int spare = !end && lv_spare(&spares, pkt->data, pkt->size);
    int what = LV_SHOW;
    if (!end) {
      v->thin.ease = nolf || big ? 1 : ease;
      if (!v->pictures && !v->weighing) lv_thin_look(&v->thin, began, t, speed, sw_lead(v, late), more > 0);
      what = lv_thin_came(&v->thin, t, spare);
      v->load_spare = (int)(v->thin.spare * 100);
    }
    if (what == LV_LEAVE_OUT) { av_packet_free(&pkt); v->st_nonref++; continue; }
    if (what == LV_UNSEEN) { if (at.nun == 32) memmove(at.un, at.un + 1, (size_t)--at.nun * sizeof *at.un); at.un[at.nun++] = t; }
    const int going = at.out >= 0;
    if ((end || pkt->size) && avcodec_send_packet(v->vctx, end ? NULL : pkt) == 0)
      while (v->run && v->vflush == at.seen && avcodec_receive_frame(v->vctx, v->vframe) == 0) {
        soft_picture(v, &at, v->vframe->best_effort_timestamp != AV_NOPTS_VALUE ? v->vframe->best_effort_timestamp : t);
        av_frame_unref(v->vframe);
      }
    av_packet_free(&pkt);
    int64_t took = now_us() - began - at.waited;
    cost += (took - cost) / 8;
    v->soft_us = (int)cost;
    // (how long one takes shows only while they come one after another, as fast as they can: after any wait the next ones
    //  are done already)
    if (at.waited > 3000 || end) { busy = 0; v->load_full = 1; }
    else if (going && ++busy > DECODERS) {
      lv_thin_took(&v->thin, spare, (double)took / 1000);
      if (v->load_n < 1000) { v->load_us += (int)took; __sync_synchronize(); v->load_n++; }
    }
  }
  flag_set(v->vdec_done, 1);
  return NULL;
}
static int soft_open(LvVideo *v, const AVCodecParameters *cp) {
  const AVCodec *c = avcodec_find_decoder(cp->codec_id);
  if (!c) {
    if (cp->codec_id == AV_CODEC_ID_NONE) because(1, "it's of a kind the app doesn't know"); else because(1, "its kind (%s) isn't one the app can decode", avcodec_get_name(cp->codec_id));
    return -1;
  }
  if (cp->width < 0 || cp->height < 0 || cp->width > 8192 || cp->height > 8192) { because(1, "%d x %d is too big for the Vita", cp->width, cp->height); return -1; }
  because(0, "there's not enough memory for it now");
  size_t need = FRAME(cp->width, cp->height);
  if (v->pictures) { // (one in the taker's hands, the others for it to go on with)
    // (a preview isn't worth the memory the rest of the app lives on: a 4K one's decoder keeps eight pictures of 13 MB. With
    //  less than this left, the app let go of all it keeps ahead: every other preview too, and began with this one again)
    const size_t each = lv_ready_each(cp);
    if (each > 6 << 20 ? each * 8 + (24u << 20) > lv_big_free() : each * 10 > lv_big_free() + (32u << 20)) return -1;
    v->npic = need > 6 << 20 ? 2 : 4;
    for (int k = 0; k < v->npic; k++) if (!(v->held[k] = av_frame_alloc())) return -1;
  } else {
    if (!chip_take(v)) { because(0, "the video before it is still closing"); return -1; }
    // (the size it's drawn in (soft_draw), as the file says it; 480p at least and 1080p at most)
    { const int by = lv_less_by(cp->width, cp->height); need = FRAME(cp->width >> by, cp->height >> by); }
    if (need < 864 * 480 * 3 / 2) need = 864 * 480 * 3 / 2;
    if (need > 1920 * 1088 * 3 / 2) need = 1920 * 1088 * 3 / 2;
    v->pic_cap = (uint32_t)need;
    v->npic = lv_vmem_frames(v->pic, LV_PICS, SHOWN + 3, v->pic_cap, LV_VM_PIECE | LV_VM_VIDEO | LV_VM_MAIN);
    if (v->npic < SHOWN + 1) { LOG("sw: room for only %d frames\n", v->npic); return -1; }
  }
  if (!(v->vframe = av_frame_alloc())) return -1;
  lv_big_spare(v->pictures);
  // (several pictures at a time, or, where there's no memory for that, one: slower, and there all the same)
  int r = -1;
  for (int one = 0; one < 2 && r < 0; one++) {
    if (!(v->vctx = avcodec_alloc_context3(c))) continue;
    lv_threads_decode(v->pictures ? 2 : 1); // (previews: after everything else)
    if (avcodec_parameters_to_context(v->vctx, cp) >= 0) {
      lv_ready_threads(v->vctx, cp, 0);
      const int many = v->vctx->thread_count != 1;
      if (one || (v->pictures && lv_ready_each(cp) > 6 << 20)) v->vctx->thread_count = 1; // (each thread more has a picture more)
      if (v->pictures || lv_less_by(cp->width, cp->height)) v->vctx->skip_loop_filter = AVDISCARD_ALL;
      v->vctx->lowres = lv_ready_lowres(cp);
      v->vctx->pkt_timebase = MS;
      r = avcodec_open2(v->vctx, c, NULL);
      if (r < 0 && !many) one = 2;
    }
    lv_threads_decode(0);
    if (r < 0) avcodec_free_context(&v->vctx);
  }
  if (r < 0) return -1;
  no_reason[0] = 0;
  v->w = cp->width; v->h = cp->height;
  LOG("sw: %s %dx%d, %d at a time, %d frames\n", c->name, v->w, v->h, v->vctx->active_thread_type ? v->vctx->thread_count : 1, v->npic);
  return 0;
}

// ---------- the reader ----------
// Reads the file, decodes its sound, and hands the pictures' packets to their decoder; as far ahead as
// there's room for, paused or not (a download goes on filling it meanwhile).
static void *sw_read_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 1); // (off the drawing thread's core)
  // (it only reads and decodes the sound: ahead of the app's other workers, and of the pictures decoded
  //  in software, so a busy moment elsewhere doesn't run the sound and the pictures dry)
  LvVideo *v = arg;
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), v->pictures ? LV_PRIO + 8 : LV_PRIO - 8);
  AVPacket *pkt = av_packet_alloc();
  AVFrame *af = av_frame_alloc();
  int16_t *pcm = malloc(48000 * 2 * sizeof(int16_t));
  int first = 1, tight = 1, bad = 0;
  int64_t end = 0; // (how far this round's pictures go, ms from its start; 0 none yet)
  while (v->run && pkt && af && pcm) {
    if (v->seek_to >= 0 && !first) { if (sw_seek_now(v)) { tight = 1; end = 0; } continue; }
    if (v->snd_back == 1) { if (sw_sound_from(v)) tight = 1; continue; }
    if (v->aq_n) {
      aq_feed(v, af, pcm);
      // (at the usual speed again, with sound kept from before: that first, so it's read no further ahead than ever. Unless the pictures want more)
      pthread_mutex_lock(&v->mx);
      while (v->aq_n && !aq_due(v) && v->speed == 100 && v->vq_n > 12 && v->run && !v->hold && !sw_called(v)) pthread_cond_wait(&v->cv, &v->mx);
      const int more = aq_due(v) && v->speed == 100 && !sw_called(v); // (called elsewhere, nothing's fed: it went round here for good, and nothing more was read)
      pthread_mutex_unlock(&v->mx);
      if (more) continue;
    }
    const int cut = v->cut; // (it goes round no more: this is the end)
    int r = cut ? AVERROR_EOF : av_read_frame(v->fmt, pkt);
    int mine = r >= 0 && (pkt->stream_index == v->vs || (pkt->stream_index == v->as && v->actx));
    if (first && (r < 0 || mine)) {
      // (a file that doesn't start at 0, cut out of a longer one: its first time is 0 here)
      int64_t t = r < 0 ? AV_NOPTS_VALUE : pkt_time(pkt, AV_NOPTS_VALUE);
      if (t != AV_NOPTS_VALUE) t = av_rescale_q(t, v->fmt->streams[pkt->stream_index]->time_base, MS);
      if (t != AV_NOPTS_VALUE && t > 500) v->t0 = t;
      first = 0;
      if (v->grow && !v->grow->done) grow_places(v);
    }
    if (v->seek_to >= 0) { if (r >= 0) av_packet_unref(pkt); continue; } // (what was read, cut short for it perhaps, is from before)
    if (r < 0) {
      if (r != AVERROR_EOF && !v->io->eof_reached && ++bad < 20) continue; // (a damaged part: there may be more after it)
      bad = 0;
      pthread_mutex_lock(&v->mx);
      if (cut) { v->cut = 0; if (v->loop_len > 0) end = v->loop_len; }
      if (v->loop) v->eof = 0;
      int64_t snd = v->ring_end * 1000 / v->per_s - v->loop_at;
      if (v->as >= 0 && v->speed == 100 && !v->mute && end && snd > end) end = snd; // (its sound's longer)
      pthread_mutex_unlock(&v->mx);
      if (end && !v->duration) v->duration = (uint64_t)end;
      if (v->loop && end > 200) {
        // (looping: from the start again at once, while its end still plays, the times going on from
        //  there. Sought back once it had all played, it stood still for a moment every round)
        if (v->grow && v->grow->at ? seek_file(v, 0) : av_seek_frame(v->fmt, -1, v->t0 * 1000, AVSEEK_FLAG_BACKWARD) >= 0) {
          if (v->actx && !v->aq_n) avcodec_flush_buffers(v->actx); // (else once what's kept of this round is decoded)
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
      while (v->run && !sw_called(v)) { // (at the end: until a seek, or the sound's wanted again)
        if (aq_due(v)) { pthread_mutex_unlock(&v->mx); aq_feed(v, af, pcm); pthread_mutex_lock(&v->mx); continue; }
        pthread_cond_wait(&v->cv, &v->mx);
      }
      pthread_mutex_unlock(&v->mx);
      continue;
    }
    bad = 0;
    if (!mine) { av_packet_unref(pkt); continue; }
    if (v->grow && !v->grow->done) {
      const int64_t t = pkt_time(pkt, AV_NOPTS_VALUE);
      pthread_mutex_lock(&v->mx);
      if (pkt->pos >= 0) v->rd_at[pkt->stream_index == v->as] = pkt->pos + pkt->size;
      if (t != AV_NOPTS_VALUE) v->read_ms = av_rescale_q(t, v->fmt->streams[pkt->stream_index]->time_base, MS) - v->t0;
      pthread_mutex_unlock(&v->mx);
    }
    if (pkt->stream_index == v->as) {
      if (v->speed == 200 || (v->speed == 100 && v->aq_n)) aq_put(v, pkt, &tight, af, pcm);
      else if (v->speed == 100) sw_sound(v, pkt, v->loop_at, af, pcm, &tight);
      av_packet_unref(pkt);
      continue;
    }
    // (gone back for the sound: the pictures up to where it was are here already)
    const int64_t pos = pkt->pos;
    const int there = v->skip_pos >= 0 && (v->loop_at < v->skip_round || (v->loop_at == v->skip_round && pos >= 0 && pos <= v->skip_pos));
    if (!there) v->skip_pos = -1;
    // (its times on the player's own scale: ms, the file's own start taken off, the rounds before added)
    AVRational tb = v->fmt->streams[v->vs]->time_base;
    int64_t add = v->loop_at - v->t0, len = av_rescale_q(pkt->duration, tb, MS);
    if (pkt->pts != AV_NOPTS_VALUE) pkt->pts = av_rescale_q(pkt->pts, tb, MS) + add;
    if (pkt->dts != AV_NOPTS_VALUE) pkt->dts = av_rescale_q(pkt->dts, tb, MS) + add;
    int64_t to = pkt_time(pkt, v->loop_at + end) - v->loop_at + (len > 0 && len < 1000 ? len : 33);
    if (to > end) end = to;
    if (there) { av_packet_unref(pkt); continue; }
    // (read on while there's room, so the sound behind it keeps coming. Moved there, not copied: one
    //  allocation and reference less per picture)
    AVPacket *c = av_packet_alloc();
    if (!c) { av_packet_unref(pkt); continue; }
    av_packet_move_ref(c, pkt);
    pthread_mutex_lock(&v->mx);
    while (vq_full(v) && v->run && !sw_called(v)) {
      if (aq_due(v)) { pthread_mutex_unlock(&v->mx); aq_feed(v, af, pcm); pthread_mutex_lock(&v->mx); continue; }
      pthread_cond_wait(&v->vcv, &v->mx);
    }
    if (v->run && !sw_called(v)) { v->vq_round = v->loop_at; v->vq_pos = pos; v->vq[(v->vq_r + v->vq_n) % VQ_N] = c; v->vq_n++; v->vq_bytes += (size_t)c->size; v->vq_dts = c->dts != AV_NOPTS_VALUE ? c->dts : INT64_MAX; c = NULL; pthread_cond_broadcast(&v->vcv); }
    pthread_mutex_unlock(&v->mx);
    if (c) av_packet_free(&c);
  }
  av_packet_free(&pkt);
  av_frame_free(&af);
  free(pcm);
  flag_set(v->dec_done, 1);
  return NULL;
}

// (the pictures' side let go of: the decoder, and the memory, both of which the next video needs)
static void pics_close(LvVideo *v) {
  avc_stop(&v->avc);
  free(v->avc_hdr); free(v->avc_buf);
  v->avc_hdr = v->avc_buf = NULL;
  v->avc_hdr_n = 0; v->avc_cap = 0; v->hw = 0;
  if (v->vctx) avcodec_free_context(&v->vctx);
  if (v->vframe) av_frame_free(&v->vframe);
  if (v->pictures) lv_big_spare(0);
  if (v->sws) { sws_freeContext(v->sws); v->sws = NULL; }
  for (int k = 0; k < LV_PICS; k++) if (v->held[k]) av_frame_free(&v->held[k]);
  if (v->plain) av_frame_free(&v->plain);
  free(v->small); v->small = NULL; v->small_n = 0;
  v->npic = 0;
  if (v->mem) { v->mem = 0; lv_vmem_give(); }
}
// (the file, and its header read by FFmpeg)
static int file_open(LvVideo *v) {
  if (v->grow) { if (v->path[0] && (v->gfd = sceIoOpen(v->path, SCE_O_RDONLY, 0)) < 0) return -1; } // (still downloading: read as it comes. No path: it's in memory, heads.h)
  else if (lv_open_direct(&v->lf, v->path, v->has_key ? v->key : NULL) != 0) return -1; // (FFmpeg reads 32-64 KB at a time, buffered itself)
  uint8_t *iobuf = av_malloc(64 * 1024);
  v->io_pos = 0;
  v->io = iobuf ? avio_alloc_context(iobuf, 64 * 1024, 0, v, io_read, NULL, io_seek) : NULL;
  v->fmt = avformat_alloc_context();
  if (!v->io || !v->fmt) { if (!v->io) av_free(iobuf); return -1; }
  v->fmt->pb = v->io;
  const int64_t length = v->grow ? v->grow->length : 0;
  if (length > 0) v->fmt->skip_estimate_duration_from_pts = 1; // (how long it is is known: its end isn't fetched to find out)
  LOG("sw: opening %s (%llu bytes)\n", v->path, (unsigned long long)v->lf.len);
  const int r = lv_ready_streams(&v->fmt);
  if (r < 0) { LOG("sw: open_input failed\n"); because(0, r == AVERROR(ENOMEM) ? "there's not enough memory for it now" : "it's damaged, or not a video the app knows"); return -1; }
  LOG("sw: open_input ok\n");
  if (v->fmt->duration > 0) v->duration = (uint64_t)(v->fmt->duration / 1000);
  if (length > 0) v->duration = (uint64_t)length;
  return 0;
}
static void file_close(LvVideo *v) {
  if (v->fmt) avformat_close_input(&v->fmt);
  if (v->io) { av_freep(&v->io->buffer); avio_context_free(&v->io); }
  lv_close(&v->lf);
  if (v->grow && v->gfd >= 0) { sceIoClose(v->gfd); v->gfd = -1; }
}
// What's asked of a player that's being opened, and what one that isn't to be it says of the video, for whoever opens
// it another way
typedef struct {
  int soft;     // asked: not by the H.264 hardware
  int may;      // asked: it could be made ready first (ready.h)
  int heavy;    // said: it's far more than can be decoded in time, or (weigh) more
  volatile int *quit; // asked (pictures only): it's 1 once nobody wants it any more
  int not_sys;  // said: it's nothing for the system's player
  int tried;    // said: FFmpeg has been asked already
  LvLoad load;  // said: what decoding it takes (heavy)
  char was[64]; // said: what it is
  Found *x;     // said: its index, while it's still coming; for the system's player
} Way;
#define SOFT_LIGHT 13e3 // (480p of thirty a second)
static void load_of(LvVideo *v, const AVStream *st, LvLoad *l) {
  const AVCodecParameters *cp = st->codecpar;
  const AVRational per = st->avg_frame_rate;
  const int64_t own = st->duration > 0 && st->duration != AV_NOPTS_VALUE ? av_rescale_q(st->duration, st->time_base, MS) : 0;
  *l = (LvLoad){.px = (double)cp->width * cp->height, .step = per.num > 4LL * per.den && per.num < 250LL * per.den ? 1000.0 * per.den / per.num : 1000.0 / 30, .eased = lv_ready_eased(cp), .dur = v->duration ? (double)v->duration : (double)own};
  l->each = l->px * (cp->codec_id == AV_CODEC_ID_HEVC ? 32e-6 : 17e-6) * (lv_ready_lowres(cp) ? 0.45 : 1); // (about, from what a few of them took)
}
static int sw_open(LvVideo *v, Way *way) {
  if (pthread_mutex_init(&v->mx, NULL) != 0) return -1;
  if (pthread_cond_init(&v->cv, NULL) != 0) { pthread_mutex_destroy(&v->mx); return -1; }
  if (pthread_cond_init(&v->vcv, NULL) != 0) { pthread_cond_destroy(&v->cv); pthread_mutex_destroy(&v->mx); return -1; }
  v->sync_ok = 1;
  v->vs = v->as = -1;
  v->seek_to = -1;
  v->pic_front = v->pic_prev = v->pic_prev2 = v->pic_also[0] = v->pic_also[1] = v->pic_also[2] = -1; // (none shown yet)
  v->pic_last = v->avc_first = INT64_MIN;
  v->vq_dts = INT64_MAX;
  if (file_open(v) != 0) return -1;
  LOG("sw: %u streams\n", v->fmt->nb_streams);
  for (unsigned k = v->fmt->nb_streams; k-- > 0 && lv_video_even;) {
    const AVStream *st = v->fmt->streams[k];
    if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) v->per_s = lv_pace_samples(st->avg_frame_rate.num, st->avg_frame_rate.den);
  }
  const int sound = v->pictures ? -1 : sound_of(v->fmt);
  for (unsigned n = 0; n < 2 * v->fmt->nb_streams; n++) { // (the sound that's wanted; the second time round another, if that can't be played)
    const unsigned k = n % v->fmt->nb_streams;
    AVCodecParameters *cp = v->fmt->streams[k]->codecpar;
    if (cp->codec_type == AVMEDIA_TYPE_AUDIO ? n < v->fmt->nb_streams && (int)k != sound : n >= v->fmt->nb_streams) continue;
    if (cp->codec_type == AVMEDIA_TYPE_VIDEO && v->vs < 0) {
      // (H.264 by the Vita's own hardware, the others by FFmpeg: a cover picture among them isn't the video)
      if (v->fmt->streams[k]->disposition & AV_DISPOSITION_ATTACHED_PIC) continue;
      int no = cp->codec_id != AV_CODEC_ID_H264 || way->soft ? -2 : avc_open(v, cp);
      load_of(v, v->fmt->streams[k], &way->load);
      // (just now the hardware doesn't, and up to 480p of thirty a second the processor can: then that does. In the system's
      //  player it goes at its own speed only)
      const int light = no == -1 && v->mem && !v->pictures && !lv_video_sys_only && way->load.px / way->load.step <= SOFT_LIGHT;
      if (no == -2 || light) {
        pics_close(v);
        v->vs = (int)k;
        in_words(v, way->was, sizeof way->was);
        way->tried = 1;
        if (!light) way->not_sys = 1;
        // (4K, or 1440p of sixty a second: a decoder isn't even opened for it, that alone takes a hundred megabytes)
        if (!way->heavy && way->may && way->load.px / way->load.step > 170e3 && lv_load_ready(&way->load)) { way->heavy = 1; return -1; }
        no = soft_open(v, cp);
      }
      if (no) { LOG("sw: stream %u, codec %d, %dx%d: not here\n", k, (int)cp->codec_id, cp->width, cp->height); pics_close(v); v->vs = -1; continue; }
      v->vs = (int)k;
    } else if (cp->codec_type == AVMEDIA_TYPE_AUDIO && v->as < 0 && !v->pictures) {
      const AVCodec *c = avcodec_find_decoder(cp->codec_id);
      if (!c) continue;
      v->actx = avcodec_alloc_context3(c);
      if (!v->actx) continue;
      v->actx->pkt_timebase = v->fmt->streams[k]->time_base; // (the samples it leaves out at the start: their time taken off with them)
      // (a disc's DTS and TrueHD don't say what their samples are before the first of them: sw_sound sees then. Taken for
      //  a sound that can't be played, they were silent)
      int known = 0, bad = avcodec_parameters_to_context(v->actx, cp) < 0 || avcodec_open2(v->actx, c, NULL) < 0;
      if (!bad) {
        known = v->actx->sample_fmt != AV_SAMPLE_FMT_NONE && v->actx->sample_rate > 0 && v->actx->ch_layout.nb_channels > 0;
        bad = known && snd_setup(v, &v->actx->ch_layout, v->actx->sample_fmt, v->actx->sample_rate) != 0;
      }
      if (bad) {
        avcodec_free_context(&v->actx);
        continue;
      }
      v->actx_rate = known ? v->actx->sample_rate : 0; v->actx_fmt = v->actx->sample_fmt; v->actx_ch = v->actx->ch_layout.nb_channels;
      v->as = (int)k;
    }
  }
  // (an MP4 says its length on its streams, not the file's, until probed: taken from the picture's)
  if (!v->duration && v->vs >= 0) {
    AVStream *st = v->fmt->streams[v->vs];
    if (st->duration > 0 && st->time_base.den) v->duration = (uint64_t)(st->duration * 1000 * st->time_base.num / st->time_base.den);
  }
  LOG("sw: video %d audio %d %dx%d%s\n", v->vs, v->as, v->w, v->h, v->per_s != 48000 ? ", on the screen's beat" : "");
  if (v->vs < 0) { if (!no_reason[0]) because(0, "there's no picture in it"); if (v->grow && !v->grow->done) v->found = found_in(v); return -1; } // (no picture we can decode)
  { const AVStream *st = v->fmt->streams[v->vs]; if (st->duration > 0 && st->duration != AV_NOPTS_VALUE) v->pics_ms = av_rescale_q(st->duration, st->time_base, MS); }
  // (four seconds of sound ahead: an MP4 keeps its sound and picture in chunks of a second or so, and
  //  with one second the reading stopped on a full sound buffer while the pictures after it waited.
  //  A whole number of sound blocks, 188 (4.01 s), so a block is mostly one piece of the ring: one copy)
  v->ring_cap = 188 * GRAIN;
  v->ring = v->pictures ? NULL : malloc((size_t)v->ring_cap * 2 * sizeof(int16_t));
  if (!v->ring && !v->pictures) return -1;
  // (its sound's times: off by up to a tenth of a second they're let be, a player's rounding or a slow
  //  drift. An old AVI's are worked out from bytes and wander: a second there)
  v->snd_slack = !strcmp(v->fmt->iformat->name, "avi") ? 48000 : 4800;
  v->wall_start = now_us();
  v->opened_us = v->wall_start;
  v->weighing = way->may && !v->hw && !way->heavy;
  v->run = v->file_run = 1;
  // (it starts held: its first picture decoded and some sound in before the clock goes, more of it for
  //  a download still coming)
  sw_hold_begin(v, v->grow && !lv_grow_over(v->grow) ? HOLD_NET : HOLD_START);
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024);
  v->vdec_started = pthread_create(&v->vdec_thread, &at, v->hw ? avc_decode_main : soft_decode_main, v) == 0;
  v->dec_started = v->vdec_started && pthread_create(&v->dec_thread, &at, sw_read_main, v) == 0;
  // (only its pictures wanted: no sound thread. It took the one sound port there is, from a video opened meanwhile)
  v->snd_started = v->dec_started && !v->pictures && pthread_create(&v->snd_thread, &at, sw_sound_main, v) == 0;
  pthread_attr_destroy(&at);
  return v->snd_started || (v->dec_started && v->pictures) ? 0 : -1; // (all three, or none of it works: the sound's is the clock, and ends the hold)
}

// (a thread's end waited for, until `by`: 1 it's over, and gone)
static int ended_by(volatile int *done, int *started, pthread_t t, int64_t by) {
  if (!*started) return 1;
  while (!flag_get(*done)) { if (now_us() >= by) return 0; sceKernelDelayThread(3000); }
  pthread_join(t, NULL);
  *started = 0;
  return 1;
}
// What a player holds, let go as its threads end, each part once nothing uses it any more; those still
// at it waited for up to `ms`. 1 all of it is; 0 a thread hasn't stopped yet: called again later
// (lv_video_reap). The pictures' side first and by itself: a reader waiting on the memory card or the
// network used to keep the decoder and 40 MB of frames with it, for good.
static int sw_close(LvVideo *v, int ms) {
  int64_t by = now_us() + ms * 1000LL;
  v->run = 0;
  if (v->sync_ok) { pthread_mutex_lock(&v->mx); pthread_cond_broadcast(&v->cv); pthread_cond_broadcast(&v->vcv); pthread_mutex_unlock(&v->mx); }
  const int decoded = v->vdec_started;
  // (the frames go once nobody reads or writes them any more)
  if (ended_by(&v->vdec_done, &v->vdec_started, v->vdec_thread, by)) { if (decoded) tell(v); pics_close(v); }
  int snd = ended_by(&v->snd_done, &v->snd_started, v->snd_thread, by), dec = ended_by(&v->dec_done, &v->dec_started, v->dec_thread, by);
  if (!snd || !dec || v->vdec_started) { LOG("video: closed but for its%s%s%s\n", v->vdec_started ? " pictures" : "", snd ? "" : " sound", dec ? "" : " reader"); return 0; }
  vq_drop(v, v->vq_n); aq_drop(v);
  if (v->actx) avcodec_free_context(&v->actx);
  if (v->swr) swr_free(&v->swr);
  file_close(v);
  free(v->ring);
  // (kept, one lock and two conditions stayed behind with every video played: the system has only so many)
  if (v->sync_ok) { pthread_cond_destroy(&v->vcv); pthread_cond_destroy(&v->cv); pthread_mutex_destroy(&v->mx); v->sync_ok = 0; }
  return 1;
}

// How fast it goes on, faster than usual: by the pictures that are ready (pace.h), and never past the last of them: the
// clock waits there, not a second later, for the next. A download that's still coming slows it too, as what's here of it
// gets short: down to the usual speed, which it was let begin at. Each screen, under v->mx
static void sw_rate(LvVideo *v, int64_t t, int sure) {
  const int over = v->eof && !v->vq_n && !v->vbusy;
  const int64_t last = sure ? v->pic_ms[v->pic_q[sure - 1]] : v->pic_front >= 0 ? v->pic_ms[v->pic_front] : INT64_MIN;
  double far = 1;
  if (v->grow && !v->grow->done && v->ahead_at && !over) far = ((double)v->ahead.lead - 1500) / 3000;
  int64_t c = sw_clock_us(v, t);
  if (!over) {
    int most = v->npic - SHOWN - 2;
    if (v->speed >= 400 && most > 5) most = 5; // (no more are kept ready then: pic_free)
    lv_rate_step(&v->rate, sure, most, v->speed, far);
    if (last != INT64_MIN && c > last * 1000) c = last * 1000;
  }
  v->clock_us = c;
  v->wall_start = t;
}
// Back at the usual speed: what's ready by then is far apart, as it was wanted (four times as fast, every fourth picture or
// so), and at the usual speed each of them stood there for up to a fifth of a second. So it comes down as they run out: no more than
// two screens or so each, until what follows is as close as it should be. The sound waits for that (sw_sound_joins)
static void sw_slows(LvVideo *v, int64_t t, int sure) {
  const int64_t c = sw_clock_us(v, t);
  if (sure > 0 && v->pic_front >= 0) {
    const AVRational per = v->fmt->streams[v->vs]->avg_frame_rate;
    const double as_filmed = per.num > 4LL * per.den && per.num < 250LL * per.den ? 1000.0 * per.den / per.num : 1000.0 / 30;
    double far = 0; // (how far the next two are at most, ms)
    for (int k = 0, from = v->pic_front; k < 2 && k < sure; from = v->pic_q[k++]) { const double d = (double)(v->pic_ms[v->pic_q[k]] - v->pic_ms[from]); if (d > far) far = d; }
    double to = far < as_filmed * 1.4 ? 100 : far / (LV_SCREEN_MS * 2.1) * 100;
    if (to < 100) to = 100;
    if (to < v->rate.now) v->rate.now += (to - v->rate.now) * 0.4;
  } else v->rate.now += (100 - v->rate.now) * 0.4; // (none's ready: nothing far apart to get past)
  if (v->rate.now < 104) v->rate.now = 100;
  v->clock_us = c;
  v->wall_start = t;
}
// One picture for good, its sound going on or not: never let stand like that, whatever holds it up. Four seconds in which one
// is overdue, or the clock doesn't move, with nothing it could be waiting for: it's sent to where it is, as a skip would,
// and if that doesn't help it has failed, and the screen plays it on from there another way. Each screen, under v->mx
// (picked: there's a new one on this one)
static void sw_watch(LvVideo *v, int64_t t, int picked) {
  const int64_t c = sw_clock(v), late = c - 15 * v->speed;
  const int due = (v->pic_qn && v->pic_ms[v->pic_q[0]] < late) || (v->vq_n && pkt_time(v->vq[v->vq_r], INT64_MAX) < late);
  const int waits = v->paused || v->hold || v->starved || v->ended || v->opening || (v->eof && !v->vq_n && !v->vbusy) || (v->seek_to >= 0 && t - v->ask_at < 8000000);
  if (picked || waits || t - v->watch_seen > 500000 || (!due && llabs(c - v->watch_ms) > 500)) { v->watch_at = t; v->watch_ms = c; }
  v->watch_seen = t;
  if (t - v->watch_at < 4000000) return;
  v->watch_at = t;
  LOG("video: it stands at %lld ms (clock %lld, %d packets, %d pictures, %d of sound, speed %d, seek %lld)\n", (long long)v->pos_ms, (long long)c, v->vq_n, v->pic_qn, v->ring_n, v->speed, (long long)v->seek_to);
  v->n_stood++;
  if (v->stood_at && t - v->stood_at < 60000000) { v->failed = 1; return; }
  v->stood_at = t;
  sw_ask(v, v->seek_to >= 0 ? v->seek_to : v->pos_ms > 0 ? v->pos_ms : 0, 0);
}
// The picture for the screen being drawn: the one whose time has come, or the one before still. As it
// was decoded, in its frame: nothing copied, and no wait for the GPU, which may still be drawing the
// two before (they're left alone until it's done).
static vita2d_texture *sw_frame(LvVideo *v) {
  pthread_mutex_lock(&v->mx);
  // (the time: the screen's own beat, the last blank plus one screen (when this one shows), so the clock
  //  moves on by exactly a screen each time; when drawing got here varied by milliseconds.
  //  Taken as it is while it stands still: paused, held, a seek, the sound late. Not whenever the reader
  //  waited on a download, as before: it reads ahead, so it waits there most of the time with seconds
  //  still to play, and every video playing as it downloaded juddered)
  int64_t t = now_us(), vs = lv_video_vsync_us, on = vs && t - vs < 40000 ? vs + 16683 : t;
  int still = v->paused || v->hold || v->seek_to >= 0 || v->dry;
  // (paused too: its clock stands, so only what a seek or a slow decoder still owes comes up)
  int64_t ms[LV_PICS];
  int sure = pics_sure(v);
  if (v->speed != 100 && !still) sw_rate(v, t, sure);
  else if (v->rate.now > 100 && (v->seek_to >= 0 || by_sound(v))) v->rate.now = 100; // (gone elsewhere: nothing of it is left)
  else if (v->rate.now > 100 && !still) sw_slows(v, t, sure);
  double speed = v->rate.now * 48000.0 / v->per_s;
  lv_pace_clock(&v->pace, (double)sw_clock_us(v, on) / 1000.0, on, speed, still);
  for (int k = 0; k < sure; k++) ms[k] = v->pic_ms[v->pic_q[k]];
  int pick = lv_pace_pick(&v->pace, ms, sure, speed);
  const int was = v->pic_front;
  if (pick < 0 && sure && (v->pic_front < 0 || v->pos_stale == 2)) { pick = 0; v->pace.waiting = 0; } // (the first picture, and the first from a seek: at once)
  if (pick >= 0) {
    int s = v->pic_q[pick];
    v->n_seen++; v->n_missed += (unsigned)pick;
    v->pic_qn -= pick + 1;
    memmove(v->pic_q, v->pic_q + pick + 1, (size_t)v->pic_qn * sizeof *v->pic_q);
    sure -= pick + 1;
    v->pic_last = v->pic_ms[s];
    v->pic_prev2 = v->pic_prev; v->pic_prev = v->pic_front; v->pic_front = s;
    v->pos_ms = v->loop_len > 0 ? v->pic_ms[s] % v->loop_len : v->pic_ms[s];
    if (v->pos_stale) v->pos_stale = v->pic_ms[s] < v->seek_target - 40;
    v->pix_w = v->pic_w[s]; v->pix_h = v->pic_h[s];
    if (v->speed != 100 && !v->pic_qn && !v->vq_n) pthread_cond_broadcast(&v->cv);
    if (v->pos_ms > 0) v->moved = 1;
    v->rgb = &v->pic_view[s];
    v->has_frame = 1;
    pthread_cond_broadcast(&v->vcv); // (a frame free again: the decoder goes on)
  }
  // (even motion: the picture before or after it, mixed in on a screen it has a part of. Not in a
  //  picture standing still: that's sharp)
  v->mix = NULL;
  int also = -1;
  if (!still) { v->n_scr++; v->n_new += v->pic_front != was; }
  if (lv_video_even && !still && v->pic_front >= 0) {
    int a = v->pic_prev, b = sure ? v->pic_q[0] : -1, f = v->pic_front;
    int w = lv_pace_mix(&v->pace, a >= 0 ? v->pic_ms[a] : -1, v->pic_ms[f], b >= 0 ? v->pic_ms[b] : -1, speed, &v->mix_much), s = w < 0 ? a : b;
    if (w && v->pic_w[s] == v->pic_w[f] && v->pic_h[s] == v->pic_h[f]) { v->mix = &v->pic_view[s]; also = s; }
  }
  // (a seek empties the queue, and the GPU may still be drawing the one out of it that was on the last screen)
  if (v->pic_also[2] != also || v->pic_also[1] != also || v->pic_also[0] != also) pthread_cond_broadcast(&v->vcv);
  v->pic_also[2] = v->pic_also[1]; v->pic_also[1] = v->pic_also[0]; v->pic_also[0] = also;
  if (v->eof && !v->loop && v->seek_to < 0 && !v->vq_n && !v->pic_qn && !v->vbusy && !avc_last(v) && !((v->ring_n || v->aq_n) && by_sound(v))) v->ended = 1;
  sw_watch(v, t, pick >= 0);
  pthread_mutex_unlock(&v->mx);
  if (v->has_frame) yuv_as(v->hd, v->full);
  return v->has_frame ? v->rgb : NULL;
}

// ======================= the API =======================
vita2d_texture *lv_video_mix(const LvVideo *v, double *much) {
  if (!v || !v->sw || !v->mix) return NULL;
  *much = v->mix_much;
  return v->mix;
}
int lv_video_buffering(const LvVideo *v) { return v && v->buffering; }
int lv_video_seeking(const LvVideo *v) { return v && (v->sw ? v->seek_to >= 0 || v->pos_stale : av_away(v)); }

// Players closed with a thread still at work (waiting on the memory card, or the network), let go of as
// soon as it's done. (They used to be left as they were for good, a leak each time: 40 MB of video
// memory and the only H.264 decoder there is. After one of those, every video opened in the system's own
// player, stuttering, until the app was started again.)
static LvVideo *late[16];
static int nlate;
static pthread_mutex_t late_mx = PTHREAD_MUTEX_INITIALIZER;
static int videos; // (the players there are, those still closing too)
int lv_video_any(void) { return __sync_add_and_fetch(&videos, 0) > 0; }
#ifdef LV_FF_MOV
// (whether the system's player can play this: it takes H.264 up to 720p, and no other. Asked of its header, which is read
//  for its index too where it's still coming)
static int sys_can(LvVideo *v, Way *way) {
  if (v->grow && v->grow->at) { way->not_sys = 1; return 0; } // (sent in pieces: that one plays no MPEG-TS)
  const int sound = sound_of(v->fmt);
  for (int k = 0; k < sound; k++) if (v->fmt->streams[k]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) { way->not_sys = 1; return 0; } // (it would play the first, a dub)
  for (unsigned k = 0; k < v->fmt->nb_streams; k++) {
    const AVCodecParameters *cp = v->fmt->streams[k]->codecpar;
    LvH264Sps sps;
    if (cp->codec_type != AVMEDIA_TYPE_VIDEO || v->fmt->streams[k]->disposition & AV_DISPOSITION_ATTACHED_PIC) continue;
    way->not_sys = cp->codec_id != AV_CODEC_ID_H264 || (long)cp->width * cp->height > AVC_MOST || cp->width > 1280 || cp->height > 1280
                || (lv_h264_parse_extradata(cp->extradata, (size_t)cp->extradata_size, &sps) == 0 && (sps.bit_depth_luma != 8 || sps.chroma_format_idc > 1));
    return !way->not_sys;
  }
  return 1;
}
#endif
// (sw: 1 our own player, 2 only its pictures, 0 the system's)
static LvVideo *video_new(const char *path, const uint8_t *key, int loop, LvGrow *g, int sw, Way *way) {
  static unsigned ids;
  lv_video_reap();
  LvVideo *v = calloc(1, sizeof *v);
  if (!v) return NULL;
  v->id = __sync_add_and_fetch(&ids, 1);
  __sync_add_and_fetch(&videos, 1);
  snprintf(v->path, sizeof v->path, "%s", path);
  if (key) { memcpy(v->key, key, 32); v->has_key = 1; }
  v->loop = loop;
  v->grow = g;
  if (g) __sync_add_and_fetch(&g->held, 1);
  v->gfd = -1;
  v->volume = SCE_AUDIO_VOLUME_0DB;
  v->speed = 100; lv_rate_new(&v->rate); v->skip_pos = -1; v->cut_at = INT64_MAX; v->bar_to = -1;
  v->per_s = 48000;
  v->add_thread = v->audio_thread = v->av_sem = -1;
  v->run = v->file_run = 1;
  v->seek_to = -1;
  v->sw = sw != 0;
  v->pictures = v->paused = sw == 2; // (its clock stands: none is late, and none left out)
  v->quit = way->quit;
  v->opening = 1;
  int can = 1;
  if (!sw) {
    const int coming = g && !g->done;
    v->found = way->x;
    way->x = NULL;
#ifdef LV_FF_MOV
    if (!v->found && !way->not_sys && !file_open(v) && (can = sys_can(v, way)) && coming) v->found = found_in(v);
    file_close(v);
    v->duration = 0;
#endif
    if (!coming) { free(v->found); v->found = NULL; }
    if (v->found) v->duration = v->found->ms;
  }
  if (can && (sw ? sw_open(v, way) : av_open(v)) == 0) { flag_set(v->opening, 0); return v; }
  LOG("video: %s didn't open in %s\n", path, sw ? "our own player" : "the system player");
  if (sw) { way->x = v->found; v->found = NULL; }
  lv_video_close(v);
  return NULL;
}
static int is_mp4(const char *path) { return ext(path, "mp4") || ext(path, "m4v") || ext(path, "mov"); } // (anything else is for our own player alone)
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

// ---- more than can be decoded in time: made ready first (ready.h) ----
const LvKeep *lv_video_ready;  // (where those are kept; NULL: none is made)
volatile int lv_video_secret;  // (nothing that's looked at stays on the card as it is: an Untraceable vault's open)
static int unwanted(const LvGrow *g) { return not_wanted || (g && g->stop); }
// (where this one's made version is, there or not. A vault's is encrypted as the vault is; one that's only looked at stays
//  behind for the next time, or, where nothing may, it's encrypted with a key that's nowhere but here, and goes too)
static int made_where(Made *m, const char *path, const uint8_t *key, const LvGrow *g) {
  SceIoStat st;
  *m = (Made){0};
  if (!lv_video_ready || (g && !g->name)) return 0;
  if (g) m->name = g->name;
  else {
    char size[24];
    if (sceIoGetstat(path, &st) < 0) return 0;
    snprintf(size, sizeof size, "%lld", (long long)st.st_size);
    m->name = lv_keep_name(path, size, key ? "k" : NULL);
  }
  m->once = g && lv_video_secret;
  if (key || m->once) { m->has_key = 1; if (m->once) lv_random(m->key, sizeof m->key); else memcpy(m->key, key, sizeof m->key); }
  lv_keep_path(lv_video_ready, m->name, ".mkv", m->to, sizeof m->to);
  lv_keep_path(lv_video_ready, m->name, m->once ? ".now.mkv" : ".part.mkv", m->part, sizeof m->part);
  return 1;
}
static LvVideo *made_there(const Made *m, int sw, int loop) {
  SceIoStat st;
  Way w = {0};
  if (m->once || sceIoGetstat(m->to, &st) < 0) return NULL;
  LvVideo *v = video_new(m->to, m->has_key ? m->key : NULL, loop, NULL, sw, &w);
  if (v) snprintf(v->was, sizeof v->was, "one from before");
  else if (!not_wanted) sceIoRemove(m->to); // (it can't be read: made anew)
  return v;
}
// (the makers whose player never came to be, still at the picture they were at)
static struct { LvReady *r; Made m; } undone[4];
// (and what was made of files that are gone, open in a player that's just closing: it goes after that)
static char unkept[4][sizeof ((Made *)0)->to];
static int gone_now(const char *path) { SceIoStat st; return sceIoRemove(path) >= 0 || sceIoGetstat(path, &st) < 0; }
static int maker_gone(LvReady *r, const Made *m, int ms) {
  const int how = lv_ready_stop(r, ms);
  if (how == 2 && !m->once) { sceIoRemove(m->to); if (sceIoRename(m->part, m->to) < 0) sceIoRemove(m->part); }
  else if (how == 2) sceIoRemove(m->part);
  return how;
}
// How long its pictures take, against how long they last: some of them are waited for (whoever opens it does, 2.5 s at
// most). 1: it's too much
static int weigh(LvVideo *v, const LvGrow *g, Way *way) {
  LvLoad *l = &way->load;
  int n = 0;
  if (!v->weighing) return 0;
  if (l->px / l->step > SOFT_LIGHT && l->dur > 0) {
    for (const int64_t by = now_us() + 2500000; now_us() < by && !unwanted(g) && !v->failed && !v->ended; sceKernelDelayThread(5000)) {
      n = v->load_n;
      if (n >= 10 || (n >= 4 && v->load_us / n < l->step * 500) || (v->load_full && n < 4)) break;
    }
    if (n >= 4) l->each = v->load_us / 1000.0 / n;
    else if (v->load_full) l->each = 0; // (it has time to spare)
    l->share = v->load_spare / 100.0;
  } else l->each = 0;
  v->weighing = 0;
  const int much = lv_load_ready(l);
  LOG("sw: %.1f ms a picture (%d of them), %.1f ms apart, %.0f%% needn't be decoded: %s\n", l->each, n, l->step, l->share * 100, much ? "too much" : "as it is");
  return much;
}
// (what the app was still making when it was last closed, or went down: nobody can play it)
static void made_tidy(void) {
  static int once;
  if (__sync_lock_test_and_set(&once, 1)) return;
  for (int k = 0; k < lv_video_ready->parts; k++) {
    char p[300], f[600];
    snprintf(p, sizeof p, "%s/%02x", lv_video_ready->dir, k);
    for (int left = 1; left;) { // (looked at again after each that goes)
      const SceUID d = sceIoDopen(p);
      SceIoDirent e;
      left = 0;
      if (d < 0) break;
      while (!left && (memset(&e, 0, sizeof e), sceIoDread(d, &e) > 0)) if (strstr(e.d_name, ".part.") || strstr(e.d_name, ".now.")) { snprintf(f, sizeof f, "%s/%s", p, e.d_name); left = 1; }
      sceIoDclose(d);
      if (left && sceIoRemove(f) < 0) break;
    }
  }
}
static LvVideo *make_open(const char *path, const uint8_t *key, int loop, LvGrow *g, const Made *m, const Way *way) {
  SceIoDevInfo card;
  char dev[16];
  made_tidy();
  // (room for it, and to spare: it's a megabyte or less a second)
  memset(&card, 0, sizeof card);
  snprintf(dev, sizeof dev, "%.*s", (int)(strchr(m->part, ':') ? strchr(m->part, ':') - m->part + 1 : 0), m->part);
  if (sceIoDevctl(dev, 0x3001, NULL, 0, &card, sizeof card) >= 0 && (double)card.free_size < way->load.dur * 1000 + 100e6) { LOG("ready: no room for it on the card\n"); return NULL; }
  // (the one that was tried is gone first: it has the memory)
  for (const int64_t by = now_us() + 4000000; lv_video_reap() && now_us() < by && !unwanted(g);) sceKernelDelayThread(10000);
  lv_keep_folder(lv_video_ready, m->name);
  LvReady *r = unwanted(g) ? NULL : lv_ready_start(path, key, g, m->part, m->has_key ? m->key : NULL, &way->load);
  if (!r) return NULL;
  int first;
  while ((first = lv_ready_first(r, 200)) == 0 && !unwanted(g)) ;
  Way w = {0};
  LvVideo *v = first > 0 && !unwanted(g) ? video_new(m->part, m->has_key ? m->key : NULL, loop, lv_ready_grow(r), 1, &w) : NULL;
  if (v) {
    v->maker = r; v->made = *m;
    snprintf(v->was, sizeof v->was, "%s", way->was);
    return v;
  }
  if (!maker_gone(r, m, 100)) {
    int at = -1;
    while (at < 0) {
      pthread_mutex_lock(&late_mx);
      for (int k = 0; k < 4 && at < 0; k++) if (!undone[k].r) { undone[k].r = r; undone[k].m = *m; at = k; }
      pthread_mutex_unlock(&late_mx);
      if (at < 0) { lv_video_reap(); sceKernelDelayThread(20000); }
    }
  }
  return NULL;
}

// By our own player: as it is, or, where that's too much, made ready first; as it is all the same where that can't be done
static LvVideo *ours_open(const char *path, const uint8_t *key, int loop, LvGrow *g, const Made *m, Way *w) {
  LvVideo *v = video_new(path, key, loop, g, 1, w);
  if (v && w->may && weigh(v, g, w)) { lv_video_close(v); v = NULL; w->heavy = 1; }
  if (v || !w->heavy || unwanted(g)) return v;
  v = make_open(path, key, loop, g, m, w);
  return v || unwanted(g) ? v : video_new(path, key, loop, g, 1, w);
}
enum { HOW_USUAL, HOW_SYS, HOW_SOFT }; // (as set; by the system's player; not by the hardware at all)
static LvVideo *video_open2(const char *path, const uint8_t *key, int loop, LvGrow *g, int how) {
  const int mp4 = is_mp4(path), own = !mp4;
  // (asked for of the system's player: the hardware showed nothing of it. So if that one can't either, not by that again)
  Way w = {.soft = how == HOW_SOFT || how == HOW_SYS};
  Made m;
  LvVideo *v = NULL;
  no_reason[0] = 0;
  int ours = own || (mp4 && (how == HOW_SOFT || (how != HOW_SYS && mp4_ours())));
  const int made = made_where(&m, path, key, g);
  if (made && (v = made_there(&m, 1, loop))) return v;
  w.may = made;
#ifdef LV_FF_MOV
  const int can = own || mp4;
#else
  const int can = own;
#endif
  for (int k = 0; k < 2 && !v && !unwanted(g); k++, ours = !ours) {
    if (ours && can) v = ours_open(path, key, loop, g, &m, &w);
    else if (!ours && !own && !w.not_sys && how != HOW_SOFT) v = video_new(path, key, loop, g, 0, &w);
  }
  // (H.264 that the hardware turned down, just now or for good, and the system's player too: without it, then)
  if (!v && can && !w.tried && !unwanted(g)) { w.soft = 1; v = ours_open(path, key, loop, g, &m, &w); }
  free(w.x);
  return v;
}
LvVideo *lv_video_open(const char *path, const uint8_t *key, int loop) { return video_open2(path, key, loop, NULL, HOW_USUAL); }
LvVideo *lv_video_open_as(const char *path, const uint8_t *key, LvGrow *g, int loop, int how) { return video_open2(path, key, loop, g, how); }
LvVideo *lv_video_open_growing(const char *path, LvGrow *g, int loop, int sys) { return video_open2(path, NULL, loop, g, sys ? HOW_SYS : HOW_USUAL); }
LvVideo *lv_video_open_sys(const char *path, const uint8_t *key, int loop) { return video_open2(path, key, loop, NULL, HOW_SYS); }
LvVideo *lv_video_open_pictures(const char *path, const uint8_t *key, LvGrow *g, volatile int *stop) {
  static volatile int never;
  Made m;
  Way w = {.quit = stop ? stop : &never}; // (not `unwanted`: that's said of the one to be watched, and stays so until the next)
  LvVideo *v = made_where(&m, path, key, g) ? made_there(&m, 2, 0) : NULL;
  if (v || *w.quit) return v;
  v = video_new(path, key, 0, g, 2, &w);
  free(w.x);
  return v;
}
int lv_video_making(const LvVideo *v) { return v && v->maker && v->hold == HOLD_NET && !lv_grow_over(v->grow) ? v->made.once ? 2 : 1 : 0; }
void lv_video_forget(const char *path) {
  static const uint8_t any[32];
  Made m;
  static const char *const E[] = {"mp4", "m4v", "mov", "webm", "mkv", "avi", "wmv", "flv", "mpg", "ts"};
  int film = 0;
  for (int k = 0; k < 10; k++) film |= ext(path, E[k]);
  if (!film) return; // (a picture: nothing's made of those)
  for (int k = 0; k < 2; k++) {
    if (!made_where(&m, path, k ? any : NULL, NULL) || gone_now(m.to)) continue; // (whether it's encrypted or not)
    pthread_mutex_lock(&late_mx);
    for (int j = 0; j < 4; j++) if (!unkept[j][0]) { snprintf(unkept[j], sizeof unkept[j], "%s", m.to); break; }
    pthread_mutex_unlock(&late_mx);
  }
}
int lv_video_soft(const LvVideo *v) { return v && v->sw && !v->hw; }
int lv_video_next(LvVideo *v, int ms, int64_t *at) {
  const int64_t by = now_us() + ms * 1000LL;
  for (;;) {
    pthread_mutex_lock(&v->mx);
    int got = v->seek_to < 0 && pics_sure(v) > 0;
    const int over = v->failed || (v->eof && v->seek_to < 0 && !v->vq_n && !v->pic_qn && !v->vbusy && !avc_last(v));
    if (got) {
      const int s = v->pic_q[0];
      memmove(v->pic_q, v->pic_q + 1, (size_t)--v->pic_qn * sizeof *v->pic_q);
      if (v->pic_front >= 0 && v->held[v->pic_front]) av_frame_unref(v->held[v->pic_front]); // (its memory's for the next ones)
      v->pic_front = s; // (its frame isn't written again until the next one's asked for: no GPU draws it)
      v->pic_last = v->pos_ms = *at = v->pic_ms[s];
      v->pos_stale = 0; v->has_frame = 1;
      pthread_cond_broadcast(&v->vcv);
    }
    pthread_mutex_unlock(&v->mx);
    if (got || over || now_us() >= by) return got ? 1 : over ? -1 : 0;
    sceKernelDelayThread(1000);
  }
}
// (a frame of the processor's, for small.h to read: as it is where it's YUV in three planes, else made that first)
static int soft_whole(LvVideo *v, const AVFrame *f, LvWhole *b, int *full) {
  const AVPixFmtDescriptor *p = av_pix_fmt_desc_get(f->format);
  const int deep = p ? p->comp[0].depth - 8 : 0;
  if (!p || p->nb_components < 3 || !(p->flags & AV_PIX_FMT_FLAG_PLANAR) || (p->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT)) || deep < 0 || deep > 8 ||
      p->comp[1].plane != 1 || p->comp[2].plane != 2 || p->comp[0].step != (deep ? 2 : 1) || p->comp[0].shift || p->log2_chroma_w > 1 || p->log2_chroma_h > 1) {
    const double k = fmin(1, 960.0 / (f->width > f->height ? f->width : f->height));
    const int w = (int)(f->width * k + 1) & ~1, h = (int)(f->height * k + 1) & ~1;
    if (v->plain && (v->plain->width != w || v->plain->height != h)) av_frame_free(&v->plain);
    if (!v->plain) {
      if (!(v->plain = av_frame_alloc())) return -1;
      v->plain->width = w; v->plain->height = h; v->plain->format = AV_PIX_FMT_YUV420P;
      if (av_frame_get_buffer(v->plain, 0) < 0) { av_frame_free(&v->plain); return -1; }
    }
    v->sws = sws_getCachedContext(v->sws, f->width, f->height, f->format, w, h, AV_PIX_FMT_YUV420P, SWS_BILINEAR, NULL, NULL, NULL);
    if (!v->sws) return -1;
    sws_scale(v->sws, (const uint8_t *const *)f->data, f->linesize, 0, f->height, v->plain->data, v->plain->linesize);
    f = v->plain; p = av_pix_fmt_desc_get(f->format); *full = 0;
    *b = (LvWhole){.y = f->data[0], .u = f->data[1], .v = f->data[2], .yp = f->linesize[0], .cp = f->linesize[1], .w = w, .h = h};
    return 0;
  }
  *b = (LvWhole){.y = f->data[0], .u = f->data[1], .v = f->data[2], .yp = f->linesize[0], .cp = f->linesize[1], .w = f->width, .h = f->height, .deep = deep, .wide = !p->log2_chroma_w, .high = !p->log2_chroma_h};
  return 0;
}
int lv_video_small(LvVideo *v, const LvSmall *to, int *hd, int *full) {
  const int s = v->pic_front;
  LvWhole b;
  if (s < 0) return -1;
  const AVFrame *f = v->held[s];
  if (f) {
    *hd = is_hd((int)f->colorspace, v->w > f->width ? v->w : f->width, v->h > f->height ? v->h : f->height); *full = full_range(f);
    if (!f->data[0] || soft_whole(v, f, &b, full) != 0) return -1;
  } else { // (the hardware's, in memory the processor reads slowly)
    const SceGxmTexture *t = &v->pic_view[s].gxm_tex;
    const int pitch = (int)sceGxmTextureGetWidth(t), rows = (int)sceGxmTextureGetHeight(t), nv12 = v->chip->nv12;
    b = (LvWhole){.y = v->pic[s], .u = nv12 ? v->pic[s] + (size_t)pitch * (size_t)rows : NULL, .yp = nv12 ? pitch : pitch * 4, .cp = pitch, .w = v->pic_w[s], .h = v->pic_h[s], .slow = 1};
    *hd = nv12 && v->hd; *full = !nv12 || v->full;
  }
  const size_t room = LV_SMALL_ROOM(b.w);
  if (v->small_n < room) { free(v->small); v->small = calloc(1, room); v->small_n = v->small ? room : 0; }
  if (!v->small) return -1;
  lv_small(&b, to, v->small);
  return 0;
}
unsigned lv_video_id(const LvVideo *v) { return v ? v->id : 0; }
vita2d_texture *lv_video_frame(LvVideo *v) {
  if (!v) return NULL;
  return v->sw ? sw_frame(v) : av_frame(v);
}
int lv_video_width(const LvVideo *v) { return v ? (v->sw && v->rgb ? v->pix_w : v->w) : 0; }
int lv_video_height(const LvVideo *v) { return v ? (v->sw && v->rgb ? v->pix_h : v->h) : 0; }
int lv_video_turned(const LvVideo *v) {
  if (!v || !v->fmt || v->vs < 0) return 0;
  const AVStream *st = v->fmt->streams[v->vs];
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 31, 102)
  const AVPacketSideData *s = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
  const int32_t *m = s && s->size >= 36 ? (const int32_t *)s->data : NULL;
#else
  const int32_t *m = (const int32_t *)av_stream_get_side_data(st, AV_PKT_DATA_DISPLAYMATRIX, NULL);
#endif
  return !m || abs(m[1]) <= abs(m[0]) ? 0 : m[1] > 0 ? 1 : -1;
}
int lv_video_file_size(const LvVideo *v, int *w, int *h) {
  if (!v || v->was[0] || v->w <= 0 || v->h <= 0) return 0;
  *w = v->w; *h = v->h;
  return 1;
}
int lv_video_failed(const LvVideo *v) {
  if (!v) return 0;
  if (v->failed) return 1;
  // (FFmpeg's way, ten seconds open, not paused, and not one picture yet: not playing. A picture
  //  shown that hasn't moved yet is a slow start, not a failure: handing it to the system player
  //  then lost a video that was about to play)
  if (v->grow && !v->grow->done) return 0; // (still downloading: waiting on it isn't failing)
  return v->sw && !v->paused && !v->moved && !v->has_frame && v->opened_us && now_us() - v->opened_us > 10000000;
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
  // (the system player's: nothing's asked of it while it's being sent elsewhere)
  return av_awaits(v) && !v->av_job ? (uint64_t)v->seek_to : av_away(v) ? (uint64_t)v->av_to : v->ready ? sceAvPlayerCurrentTime(v->h_av) : 0;
}
// (a seek can go to a key frame near by rather than to the place itself, and the system's player says where it was for a
//  while yet: a bar that went by that ran on, back and on again)
int64_t lv_video_bar(LvVideo *v) {
  if (!v) return 0;
  const int64_t at = (int64_t)lv_video_pos(v);
  if (v->bar_to >= 0) {
    const int64_t t = now_us() - v->bar_at;
    if (t > 12000000 || (!lv_video_seeking(v) && (v->sw || llabs(at - v->bar_to) < 4000 || t > 2500000))) v->bar_to = -1;
  }
  return v->bar_to >= 0 ? v->bar_to : at;
}
int64_t lv_video_shown(const LvVideo *v) {
  if (!v || !v->has_frame) return -1;
  return v->pos_ms;
}
uint64_t lv_video_duration(const LvVideo *v) { return v ? v->duration : 0; }
// (a file still downloading: where its byte `pos` is in time, and the other way round, by its index, or by its share
//  of the whole. Our own player's under v->mx)
static const LvPlaces *grow_index(const LvVideo *v) { return v->sw ? v->pl[0].n > 1 ? v->pl : NULL : v->found ? v->found->pl : NULL; }
static int64_t grow_ms(const LvVideo *v, int64_t pos) {
  const LvPlaces *p = grow_index(v);
  const int64_t all = v->grow->total;
  if (p) return lv_places_ms(p, pos);
  return all > 0 ? (int64_t)((double)pos * (double)v->duration / (double)all) : 0;
}
static int64_t grow_pos(const LvVideo *v, int64_t ms) {
  const LvPlaces *p = grow_index(v);
  if (p) return lv_places_pos(p, ms);
  return v->duration ? (int64_t)((double)ms * (double)v->grow->total / (double)v->duration) : 0;
}

int lv_video_parts(LvVideo *v, int32_t (*ms)[2], int most) {
  LvGrow *g = v ? v->grow : NULL;
  int64_t ab[LV_PIECES][2];
  int n = 0;
  if (!g || g->done) return 0;
  if (!v->duration || g->total <= 0) return -1;
  const int pieces = g->here(g, ab, LV_PIECES);
  if (pieces < 0) return -1;
  if (v->sw) pthread_mutex_lock(&v->mx);
  for (int k = 0; k < pieces && n < most; k++) {
    int64_t a = ab[k][0] ? grow_ms(v, ab[k][0]) : 0, b = ab[k][1] >= g->total ? (int64_t)v->duration : grow_ms(v, ab[k][1]);
    if (a < 0) a = 0;
    if (b <= a) continue; // (its index, or where it can't be said)
    ms[n][0] = (int32_t)a; ms[n++][1] = (int32_t)b;
  }
  if (v->sw) pthread_mutex_unlock(&v->mx);
  return n ? n : -1;
}
int lv_video_waits(const LvVideo *v) {
  const LvGrow *g = v ? v->grow : NULL;
  if (!v || v->hold != HOLD_NET || !v->buffering || v->paused || !g || lv_grow_over(g)) return -1;
  // (gone to where it only comes in its turn: how much of all before that is here)
  if (g->whole && g->total > 0 && (v->sw ? v->pos_stale : 1)) {
    if (v->sw) pthread_mutex_lock((pthread_mutex_t *)&v->mx);
    const int64_t to = grow_pos(v, v->sw ? v->seek_target : av_away(v) ? v->av_to : v->pos_ms);
    if (v->sw) pthread_mutex_unlock((pthread_mutex_t *)&v->mx);
    if (to > g->have) return (int)(g->have * 99 / to);
  }
  return v->hold_pct;
}
int lv_video_in_turn(LvVideo *v, int64_t ms) {
  LvGrow *g = v ? v->grow : NULL;
  if (!g || lv_grow_over(g) || !g->whole || g->total <= 0) return 0;
  if (v->sw) pthread_mutex_lock(&v->mx);
  const int64_t to = grow_pos(v, ms);
  if (v->sw) pthread_mutex_unlock(&v->mx);
  return to > g->have;
}
int lv_video_anywhere(const LvVideo *v) {
  const LvGrow *g = v ? v->grow : NULL;
  return !g || g->done || !lv_grow_over(g);
}
int lv_video_ended(const LvVideo *v) {
  if (!v) return 0;
  if (v->sw) return v->ended;
  return v->ready && v->has_frame && !av_away(v) && now_us() - v->av_asked > 1000000 && !sceAvPlayerIsActive(v->h_av);
}
// (told to stop at its end: the reader's rounds ahead of it by then, a short one several. What's here of those goes, its
//  pictures and its sound, and this round is the last)
static void sw_round_last(LvVideo *v) {
  pthread_mutex_lock(&v->mx);
  const int64_t len = v->loop_len, at = v->pic_front >= 0 ? v->pic_ms[v->pic_front] : 0, end = len > 0 ? (at / len + 1) * len : 0;
  v->loop = 0;
  if (len > 0 && v->loop_at >= end && v->seek_to < 0) {
    while (v->vq_n && pkt_time(v->vq[(v->vq_r + v->vq_n - 1) % VQ_N], INT64_MAX) >= end) {
      AVPacket *p = v->vq[(v->vq_r + --v->vq_n) % VQ_N];
      v->vq_bytes -= (size_t)p->size;
      av_packet_free(&p);
    }
    while (v->pic_qn && v->pic_ms[v->pic_q[v->pic_qn - 1]] >= end) v->pic_qn--;
    const int64_t over = v->ring_end - end * v->per_s / 1000;
    if (over > 0) { v->ring_n -= over < v->ring_n ? (int)over : v->ring_n; v->ring_end -= over; }
    v->loop_at = end - len;
    v->cut_at = end;
    v->skip_pos = -1;
    v->cut = 1;
    pthread_cond_broadcast(&v->cv);
    pthread_cond_broadcast(&v->vcv);
  }
  pthread_mutex_unlock(&v->mx);
}
void lv_video_set_loop(LvVideo *v, int on) {
  if (!v || !on == !v->loop) return;
  if (v->sw && !on) { sw_round_last(v); return; }
  if (v->sw) {
    pthread_mutex_lock(&v->mx);
    v->cut_at = INT64_MAX;
    v->loop = 1;
    if (v->eof && !v->ended && v->seek_to < 0) { v->cut = 1; pthread_cond_broadcast(&v->cv); } // (read to its end by now: from the start again)
    pthread_mutex_unlock(&v->mx);
    return;
  }
  v->loop = !!on;
  if (!v->sw && v->h_av) sceAvPlayerSetLooping(v->h_av, on ? SCE_TRUE : SCE_FALSE);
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
      else if (!by_sound(v)) v->clock_us = sw_clock_us(v, now_us());
    }
    v->paused = on;
    pthread_mutex_unlock(&v->mx);
    return;
  }
  v->paused = on;
  if (!av_awaits(v)) av_step(v);
}
// (under v->mx: the reader woken wherever it waits: on room for sound, or for pictures (a full queue
//  there didn't hear of the seek until the decoder took one))
static void sw_ask(LvVideo *v, int64_t ms, int fast) {
  v->seek_to = ms;
  v->seek_fast = fast;
  v->ask_at = now_us();
  v->seek_ver++;
  if (v->grow) v->grow->wake(v->grow);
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
  v->bar_to = ms; v->bar_at = now_us();
  if (v->sw) {
    pthread_mutex_lock(&v->mx);
    int64_t off = ms - v->seek_target;
    if (v->hold == HOLD_SCRUB && v->seek_to < 0 && v->vfast && off < 20 && off > -20) { // (the bar let go of where it was last: it's on its way there)
      v->hold = v->grow && !lv_grow_over(v->grow) ? HOLD_NET : HOLD_START;
      v->hold_since = v->hold_moved = now_us();
      if (v->grow) v->grow->look = 0;
    } else sw_ask(v, ms, 0);
    pthread_mutex_unlock(&v->mx);
  }
  else v->seek_to = ms; // (on the next screen (av_step), or once its first picture is here)
}
// (one at a time: the next is asked for once a picture of the last is up, or it's taking too long.
//  Asked for faster than they could be shown, each cut the one before short, and dragging showed
//  nothing at all. Over a part that isn't here yet the picture stays as it is: nothing's fetched only to be
//  looked at in passing)
int lv_video_scrub(LvVideo *v, int64_t ms) {
  if (!v || !v->sw) return 0;
  ms = seek_in(v, ms);
  int64_t t = now_us();
  pthread_mutex_lock(&v->mx);
  if (ms != v->scrub_ms || t - v->scrub_at > 500000) { v->scrub_ms = ms; v->rest_at = t; }
  // (a step of 150 ms or more; at rest, the last bit too)
  int64_t off = ms - v->seek_target, step = t - v->rest_at > 200000 ? 20 : 150, at = v->grow && !v->grow->done ? grow_pos(v, ms) : -1;
  if (at >= 0 && v->grow->reach(v->grow, at) <= at) { if (!v->hold || v->hold == HOLD_NET) { sw_hold_begin(v, HOLD_SCRUB); v->vfast = 0; } }
  else if (((v->seek_to < 0 && v->pos_stale < 2) || t - v->ask_at > 1000000) && (off >= step || off <= -step || v->hold != HOLD_SCRUB || !v->vfast)) sw_ask(v, ms, 1);
  v->scrub_at = t;
  pthread_mutex_unlock(&v->mx);
  return 1;
}
void lv_video_set_volume(LvVideo *v, int vol) { if (v) v->volume = vol; }
int lv_video_sys(const LvVideo *v) { return v && !v->sw; }
int lv_video_speed(const LvVideo *v) { return v ? v->speed : 100; }
int lv_video_rate(const LvVideo *v) { return !v ? 100 : v->sw ? (int)(v->rate.now + 0.5) : v->speed; }
void lv_video_set_speed(LvVideo *v, int pct) {
  if (!v || pct == v->speed || (pct != 100 && pct != 200 && pct != 400)) return;
  if (!v->sw) return; // (faster, the system's player shows its key frames alone, one or two a second: not worth having)
  // the clock goes on from where it is, now at the new pace (on the wall clock while it's fast. Twice as fast the
  // sound goes after it, sw_fast_sound; four times as fast there's none)
  pthread_mutex_lock(&v->mx);
  int64_t t = sw_clock_us(v, now_us());
  const int64_t at = t * v->per_s / 1000000;
  // (there's some of it here for what's shown: it goes on with that, and none has to be read again)
  const int here = v->speed == 200 && pct == 100 && v->ring_n && v->ring_end - v->ring_n <= at + 2400 && v->ring_end - at > 200 * 48;
  if (pct == 400 || v->speed == 400) { aq_drop(v); v->ring_n = v->ring_r = 0; lv_stretch_new(&v->fast); }
  v->played = 0;
  v->played_at = 0;
  v->mute = v->dry = 0;
  v->clock_gen++; // (a block of sound out meanwhile isn't counted on the new clock)
  v->clock_us = t;
  v->wall_start = now_us();
  v->speed = pct;
  v->snd_back = 0;
  if (pct == 100) { const double now = v->rate.now; lv_rate_new(&v->rate); if (now > 100) v->rate.now = now; } // (sw_slows)
  // (back to normal speed: the pictures go on as they are, and the reader goes back for the sound that belongs to them
  //  (sw_sound_from): while it was fast it ran ahead for the pictures, up to twenty seconds, and left the sound out. It
  //  sought to there, before: everything decoded was thrown away, and it stood still until it was back)
  if (pct == 100 && v->as >= 0 && v->seek_to < 0) {
    if (here && !v->pos_stale) v->snd_back = 2;
    else if (v->pos_stale || v->vq_pos < 0) sw_ask(v, v->pos_stale ? v->seek_target : v->pos_ms > 0 ? v->pos_ms : 0, 0);
    else v->snd_back = 1;
  }
  pthread_cond_broadcast(&v->cv);
  pthread_cond_broadcast(&v->vcv);
  pthread_mutex_unlock(&v->mx);
}

static int let_go(LvVideo *v, int ms) {
  LvGrow *g = v->grow;
  if (!v->closed && !(v->sw ? sw_close(v, ms) : av_close(v, ms))) return 0;
  v->closed = 1;
  if (g) { g->ease = g->look = g->need = g->spare = 0; g->lead = -1; g->later = -1; __sync_sub_and_fetch(&g->held, 1); v->grow = NULL; }
  if (v->maker) { if (!maker_gone(v->maker, &v->made, ms)) return 0; v->maker = NULL; }
  memset(&v->made, 0, sizeof v->made);
  free(v);
  __sync_sub_and_fetch(&videos, 1);
  return 1;
}
int lv_video_reap(void) {
  pthread_mutex_lock(&late_mx);
  int n = 0;
  for (int k = 0; k < nlate; k++) if (!let_go(late[k], 0)) late[n++] = late[k];
  nlate = n;
  for (int k = 0; k < 4; k++) if (undone[k].r) { if (maker_gone(undone[k].r, &undone[k].m, 0)) memset(&undone[k], 0, sizeof undone[k]); else n++; }
  for (int k = 0; k < 4; k++) if (unkept[k][0]) { if (gone_now(unkept[k])) unkept[k][0] = 0; else n++; }
  pthread_mutex_unlock(&late_mx);
  return n;
}
void lv_video_close(LvVideo *v) {
  if (!v) return;
  v->run = 0;
  if (v->grow) v->grow->wake(v->grow);
  if (!let_go(v, 400)) {
    pthread_mutex_lock(&late_mx);
    if (nlate < (int)(sizeof late / sizeof *late)) late[nlate++] = v;
    pthread_mutex_unlock(&late_mx);
  }
}
// (the system player hands back a frame that's reused as soon as the next is taken: the GPU done first.
//  Our own keeps the three last shown until it is (sw_frame). No wait, which held every frame of the
//  whole app up)
int lv_video_needs_gpu_sync(const LvVideo *v) { return v != NULL && !v->sw; }
