#pragma once
#include <stdint.h>
#include <vita2d.h>

typedef struct LvVideo LvVideo;
// Any kind FFmpeg reads: H.264 decoded by the Vita's own hardware, the rest in software (video.c).
// key: the vault's (NULL for a normal vault). loop: played round and round, without a stop.
LvVideo *lv_video_open(const char *path, const uint8_t *key, int loop);
// The same file through the system player (sceAvPlayer) only: when lv_video_failed for an MP4
LvVideo *lv_video_open_sys(const char *path, const uint8_t *key, int loop);
// A video still being downloaded into path: played as it comes. Its bytes come in the order they're wanted
// in (stream.c); where there are none yet the reader waits, and the clock stands still until there are enough
// to go on with (ahead.h). All this is the download's, there while a player is on it (held).
typedef struct LvGrow {
  volatile int64_t have, total; // (how many bytes of it are here, all in all; 0 or less: how many there'll be isn't known)
  volatile int done, failed;    // (all there; it broke off: 1 for good, 2 it may go on when it's asked for again)
  volatile int again;           // (and it will be, by whoever shows it: waited for as if it still came)
  volatile int whole;           // (the site only sends it from its start on: what hasn't come yet comes in its turn)
  volatile int stop;            // (whoever asked for the player doesn't want it any more: its reads give up, so it doesn't open)
  volatile int held;            // (the players on it: the file and all this stay as they are while there are any)
  int made;                     // (it isn't a download, it's being made here (ready.h): played once the rest of it will be there in time, however long that takes)
  uint64_t name;                // (which video it is, the same each time: 0 not said)
  // what its player says of itself, for the download to go by
  volatile int look;            // (it's only looking, the bar being dragged: nothing's fetched for where it reads now)
  volatile int ease;            // (what's here will last, and it needs the processor for the pictures: the rest may come slower)
  volatile int lead, need;      // (how long what's here lasts from where it plays, in ms, below 0: not known; and how many bytes of it a second takes, 0: not known)
  volatile int spare;           // (how long before it's wanted the last of the rest will be here, at the speed it comes, in ms, below 0: too late)
  volatile int64_t later;       // (its sound is far from its pictures, and one of them will last a good while longer than the other: how far that one's read; -1: no)
  // and what the download says
  volatile int speed, gap;      // (bytes a second that can be counted on, 0: not known yet; the longest nothing came lately, ms)
  volatile int64_t length;      // (how long it is, ms, when the site says so, its file doesn't: 0 it's in the file)
  int64_t (*at)(struct LvGrow *g, int64_t ms, int64_t *from); // (and which byte to read from for that second of it, *from its time; NULL: the file's index says)
  // Up to n of its bytes from pos on, through fd (its file, opened by whoever reads; -1: its path is "", it's in memory): how many, 0: none of them is here, below 0: the card failed
  int (*read)(struct LvGrow *g, int fd, int64_t pos, uint8_t *b, int n);
  void (*wait)(struct LvGrow *g, int64_t pos, int ms); // (until the byte at pos is here, ms at most: it's fetched next, unless it's about to come anyway)
  void (*wake)(struct LvGrow *g);                      // (whoever waits goes on at once: closing, or it reads elsewhere)
  void (*jump)(struct LvGrow *g, int64_t pos);         // (it reads elsewhere from now on, the places before don't count any more: from pos on, below 0: not known yet)
  int64_t (*reach)(struct LvGrow *g, int64_t pos);     // (how far it's here from pos on, without a gap: pos itself, nothing)
  int (*here)(struct LvGrow *g, int64_t (*ab)[2], int most); // (what's here of it: so many pieces, in order, each from byte ab[k][0] up to ab[k][1]. Below 0: just now that can't be said. It never waits)
} LvGrow;
static inline int lv_grow_over(const LvGrow *g) { return g->done || (g->failed && !g->again); } // (no more of it will come)
// sys: by the system player (as lv_video_open_sys)
LvVideo *lv_video_open_growing(const char *path, LvGrow *g, int loop, int sys);
// Either (g: NULL, it's all there), how: 0 as it's set (lv_video_sys_only); 1 by the system player; 2 by our own, without the
// H.264 hardware
LvVideo *lv_video_open_as(const char *path, const uint8_t *key, LvGrow *g, int loop, int how);
// Any thread may open and close them; the rest is the drawing thread's.

// A video that's more than the Vita can decode in time (4K, HEVC in full HD, 1440p of sixty pictures a second) is made into
// one that isn't as it's first opened, and played from when the rest of that will be done in time (ready.h). Opening takes
// a few seconds then, and gives up when it's told that nobody wants it any more (lv_video_unwanted(1), and 0 before the next)
struct LvKeep;
extern const struct LvKeep *lv_video_ready; // (where those are kept (core/card.h); NULL: none is made)
extern volatile int lv_video_secret;        // (one that's only looked at isn't kept, and can't be read by anyone meanwhile)
void lv_video_unwanted(int on);
int lv_video_making(const LvVideo *v);      // 1: it stands still because it's being made (lv_video_waits says how near that is to being over); 2: and that isn't kept
const char *lv_video_why(int *ever);        // (none could be opened: why, "" where that isn't known. Follows "...can't be played: "; *ever: 1 it never will be)
void lv_video_forget(const char *path);     // (that file is about to go: what was made of it goes too)

// Each one opened has its own, never 0 (0: no video). To tell two apart: the next one opened often gets
// the address of the one just closed.
unsigned lv_video_id(const LvVideo *v);

// ---- its pictures without playing it (the moving previews: app/loops.c). All of it on one thread of the caller's, any but the
//      drawing one. Our own player only (NULL: it can't), with no sound, as fast as they're decoded, and at most some 30 of
//      each second. g: it's a download still coming (NULL: it isn't). *stop (or NULL): 1 from any thread, and it gives up at
//      once, wherever it waits; it's closed then as any other ----
LvVideo *lv_video_open_pictures(const char *path, const uint8_t *key, LvGrow *g, volatile int *stop);
int lv_video_soft(const LvVideo *v); // 1: decoded by the processor, not the H.264 hardware
// The next one, waited for up to ms: 1 and *at its time, 0 none yet, below 0 there are no more
int lv_video_next(LvVideo *v, int ms, int64_t *at);
// It, cut to the shape of `to` round its middle and made that size (small.h). hd: its colours are BT.709's; full: they go
// from 0 to 255. 0; below 0 there's no memory for it
struct LvSmall;
int lv_video_small(LvVideo *v, const struct LvSmall *to, int *hd, int *full);

// The newest frame (call once a frame; the texture is the player's own buffer), or NULL so far.
vita2d_texture *lv_video_frame(LvVideo *v);
// Even motion: another picture to be drawn over it on this screen, exactly where it is, see-through: *much
// of what's seen is that one's (0 to 1). Mostly NULL: only where the picture changes in the middle of it
vita2d_texture *lv_video_mix(const LvVideo *v, double *much);
extern int lv_video_even; // (1, as it starts: so, and a video of 24, 25, 30, 50 or 60 pictures a second played on the screen's own beat (pace.h))
extern volatile int64_t lv_video_vsync_us; // (main(): when the last vertical blank was waited for; frames are timed by it, not by when drawing got to them)
int lv_video_width(const LvVideo *v);
int lv_video_height(const LvVideo *v);
int lv_video_turned(const LvVideo *v); // (its file says it's to be shown turned a quarter, as a phone held upright writes it: 1 clockwise, -1 the other way. Its width and height are those of what lies in the file)
int lv_video_file_size(const LvVideo *v, int *w, int *h); // (its pictures' size in its file, whatever they're shown as. 0: not known: it's a lighter copy made of it that plays)
uint64_t lv_video_pos(const LvVideo *v);      // ms (during a seek: where it goes)
int64_t lv_video_bar(LvVideo *v);             // ms, for the bar: the same, but during a seek the very place asked for, until it's there (the drawing thread's)
int64_t lv_video_shown(const LvVideo *v);     // ms: when the picture on the screen is from (during a seek: still the one before), -1 with none
uint64_t lv_video_duration(const LvVideo *v); // ms, 0 until known
// What's here of it, for the bar: so many pieces, in order, each from ms[k][0] to ms[k][1]. 0: all of it;
// below 0: just now that can't be said (what it was the last time still goes). LV_PIECES at most, mostly one or two
enum { LV_PIECES = 64 };
int lv_video_parts(LvVideo *v, int32_t (*ms)[2], int most);
int lv_video_anywhere(const LvVideo *v);       // 1: it can go to where nothing of it is here yet, too
int lv_video_in_turn(LvVideo *v, int64_t ms);  // 1: there it has to wait until all before that is here (the site only sends it from its start on)
int lv_video_waits(const LvVideo *v);          // how near a wait for its download is to being over, in percent; below 0: it doesn't wait for that
int lv_video_ended(const LvVideo *v);
void lv_video_set_loop(LvVideo *v, int on); // (round and round, or to the end of this round and no further. Told to go round once it has ended: lv_video_seek to 0)
int lv_video_sys(const LvVideo *v);    // (1: it's the system's player)
int lv_video_failed(const LvVideo *v); // (it couldn't be played: the system player couldn't read it, or the hardware turned its picture down)
// 1: waiting on its download (the picture still, a spinner over it), or a start or seek taking a moment
int lv_video_buffering(const LvVideo *v);
// 1 while a seek's asked or no picture from it is shown yet (the frame on screen is from before it)
int lv_video_seeking(const LvVideo *v);

int lv_video_paused(const LvVideo *v);
void lv_video_pause(LvVideo *v, int on);
void lv_video_seek(LvVideo *v, int64_t ms);
// The bar being dragged: the key frame nearest `ms` shown as soon as it's there, without sound (call
// it as often as you like: the next is only looked for once the last is up). lv_video_seek on letting
// go, to go there exactly and play on. 0: this player can't (seek now and then instead).
int lv_video_scrub(LvVideo *v, int64_t ms);
void lv_video_set_volume(LvVideo *v, int vol);
// 100 (normal), 200 or 400: faster; twice with its sound at its own pitch (stretch.h), four times without; as fast as that where its pictures can be decoded in time, and else as
// fast as they can, always smoothly (lv_video_rate: what it really goes at just now, percent)
void lv_video_set_speed(LvVideo *v, int pct);
int lv_video_speed(const LvVideo *v);
int lv_video_rate(const LvVideo *v);
// 1 when the player swaps frame buffers synchronously with the caller (sceAvPlayer), 0 for lockstep ring buffers.
int lv_video_needs_gpu_sync(const LvVideo *v);
void lv_video_close(LvVideo *v);
// (closed ones whose threads hadn't stopped in time, let go of if they have by now: how many are left. Not
//  the drawing thread's: it may take a few ms)
int lv_video_reap(void);
int lv_video_any(void); // (is there one, or one still closing? What can wait, on the card, waits: core/card.h)
int lv_video_pool_trim(void); // (the video memory kept between videos let go, when none is playing: 1 if there was any)
uint32_t lv_video_room(int sys); // (how much video memory should be free before one is opened; sys: in the system player)
// How this Vita's H.264 hardware hands its pictures over, as it was found when the first video opened, in a few words
// ("": no video yet). For telling someone what it does, when a video's pictures come out of order
const char *lv_video_order(void);
// The last video our own player played, in words: its kind and size, what decoded it, how long a picture took ("" none yet)
const char *lv_video_told(void);
const char *lv_video_chip(void); // (why the last one wasn't played with the H.264 hardware, "": it was, or it isn't known)
// A big picture's decoder (1080p) takes more of the video memory than there may be: how much should be free, asked by the
// thread that opens it. The drawing thread sees to it, then says so: it's waited for, 400 ms at most. 0: nothing's asked
uint32_t lv_video_wants(void);
void lv_video_made_room(void);
// Where it's noted, on the card, which ways into the H.264 hardware are being tried: one that took the app down with it isn't
// tried again (video.c, avc_note), until it's asked for with this. Set before the first video
extern const char *lv_video_notes;
void lv_video_retry(void);
