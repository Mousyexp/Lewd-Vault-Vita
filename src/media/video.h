#pragma once
#include <stdint.h>
#include <vita2d.h>

typedef struct LvVideo LvVideo;
// MP4/M4V/MOV play in hardware, WebM/MKV (VP8/VP9) and AVI in software (video.c).
// key: the vault's (NULL for a normal vault). loop: played round and round, without a stop.
LvVideo *lv_video_open(const char *path, const uint8_t *key, int loop);
// The same file through the system player (sceAvPlayer) only: when lv_video_failed for an MP4
LvVideo *lv_video_open_sys(const char *path, const uint8_t *key, int loop);
// A file still being downloaded into path: played as it comes (reads wait for the bytes; the clock
// stops until a few seconds are in when it's caught up with, then goes on). g is the download's, kept
// while a player is on it (held).
typedef struct LvGrow {
  volatile int64_t have, total; // (bytes there; 0 or less: how many there'll be isn't known)
  volatile int done, failed;    // (all there; no more will come)
  volatile int stop;            // (whoever asked for the player doesn't want it any more: its reads give up, so it doesn't open)
  volatile int held;            // (the players on it: the file and all this stay as they are while there are any)
  // A file with its index at its end can't start before that's here: this brings the bytes from there
  // on ahead of the rest, on the thread that waits for them, and puts them in tail (set last). It
  // stops when *cancel does. NULL: that end is waited for as the rest
  void (*bring)(struct LvGrow *g, int64_t from, volatile int *cancel);
  volatile int hurry;           // (its *cancel: closing, another seek, or all of it here now)
  volatile int ease;            // (what's here will last, and its player needs the processor for the pictures: the rest may come slower)
  const uint8_t *volatile tail; // (tail_n bytes from tail_from on)
  volatile int64_t tail_from, tail_n;
} LvGrow;
// sys: by the system player (as lv_video_open_sys)
LvVideo *lv_video_open_growing(const char *path, LvGrow *g, int loop, int sys);
// Any thread may open and close them; the rest is the drawing thread's.

// Each one opened has its own, never 0 (0: no video). To tell two apart: the next one opened often gets
// the address of the one just closed.
unsigned lv_video_id(const LvVideo *v);

// The newest frame (call once a frame; the texture is the player's own buffer), or NULL so far.
vita2d_texture *lv_video_frame(LvVideo *v);
// Even motion: another picture to be drawn over it on this screen, exactly where it is, see-through: *much
// of what's seen is that one's (0 to 1). Mostly NULL: only where the picture changes in the middle of it
vita2d_texture *lv_video_mix(const LvVideo *v, double *much);
extern int lv_video_even; // (1, as it starts: so, and a video of 24, 25, 30, 50 or 60 pictures a second played on the screen's own beat (pace.h))
extern volatile int64_t lv_video_vsync_us; // (main(): when the last vertical blank was waited for; frames are timed by it, not by when drawing got to them)
int lv_video_width(const LvVideo *v);
int lv_video_height(const LvVideo *v);
uint64_t lv_video_pos(const LvVideo *v);      // ms (during a seek: where it goes)
int64_t lv_video_shown(const LvVideo *v);     // ms: when the picture on the screen is from (during a seek: still the one before), -1 with none
uint64_t lv_video_duration(const LvVideo *v); // ms, 0 until known
uint64_t lv_video_here(const LvVideo *v);     // ms: how far what has downloaded goes (all of it: its length)
int lv_video_ended(const LvVideo *v);
int lv_video_failed(const LvVideo *v); // (it couldn't be played: the system player couldn't read it, or the hardware turned its picture down)
// 1: waiting on its download (the picture still, a spinner over it), or a start or seek taking a moment
int lv_video_buffering(const LvVideo *v);
// 1: it waits on its download by itself (0, the system player: the caller pauses it ahead of the download)
int lv_video_buffers_itself(const LvVideo *v);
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
// 100 (normal), 200 or 400: faster, without sound.
void lv_video_set_speed(LvVideo *v, int pct);
int lv_video_speed(const LvVideo *v);
// 1 when the player swaps frame buffers synchronously with the caller (sceAvPlayer), 0 for lockstep ring buffers.
int lv_video_needs_gpu_sync(const LvVideo *v);
void lv_video_close(LvVideo *v);
// (closed ones whose threads hadn't stopped in time, let go of if they have by now: how many are left. Not
//  the drawing thread's: it may take a few ms)
int lv_video_reap(void);
int lv_video_any(void); // (is there one, or one still closing? What can wait, on the card, waits: core/card.h)
int lv_video_pool_trim(void); // (the video memory kept between videos let go, when none is playing: 1 if there was any)
uint32_t lv_video_room(int sys); // (how much video memory should be free before one is opened; sys: in the system player)
