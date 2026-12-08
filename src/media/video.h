#pragma once
#include <stdint.h>
#include <vita2d.h>

typedef struct LvVideo LvVideo;
// MP4/M4V/MOV play in hardware, WebM/MKV (VP8/VP9) in software (video.c).
// key: the vault's (NULL for a normal vault). loop: a preview clip, played round and round.
LvVideo *lv_video_open(const char *path, const uint8_t *key, int loop);
// An MP4 still being downloaded into path: played as it comes (the player's reads wait for the bytes;
// a file with its index at the end waits for the end). g is the download's, kept until closed.
typedef struct { volatile int64_t have, total; volatile int done, failed; } LvGrow;
LvVideo *lv_video_open_growing(const char *path, const LvGrow *g);
int lv_video_buffering(const LvVideo *v);
extern volatile int64_t lv_video_vsync_us; // (main(): when the last vertical blank was waited for; frames are timed by it, not by when drawing got to them) // (1: playing as it downloads, and waiting on the download)
// The newest frame (call once a frame; the texture is the player's own buffer), or NULL so far.
vita2d_texture *lv_video_frame(LvVideo *v);
int lv_video_width(const LvVideo *v);
int lv_video_height(const LvVideo *v);
uint64_t lv_video_pos(const LvVideo *v);      // ms
uint64_t lv_video_duration(const LvVideo *v); // ms, 0 until known
int lv_video_ended(const LvVideo *v);
int lv_video_failed(const LvVideo *v); // (it couldn't be played: the system player couldn't read it, or the hardware turned its picture down)
// The same file through the system player (sceAvPlayer) only: when lv_video_failed for an MP4
LvVideo *lv_video_open_sys(const char *path, const uint8_t *key, int loop);
int lv_video_paused(const LvVideo *v);
void lv_video_pause(LvVideo *v, int on);
void lv_video_seek(LvVideo *v, int64_t ms);
void lv_video_set_volume(LvVideo *v, int vol);
// 100 (normal), 200 or 400: faster, without sound.
void lv_video_set_speed(LvVideo *v, int pct);
int lv_video_speed(const LvVideo *v);
// 1 when the player swaps frame buffers synchronously with the caller (sceAvPlayer), 0 for lockstep ring buffers.
int lv_video_needs_gpu_sync(const LvVideo *v);
void lv_video_close(LvVideo *v);
// 1 while the picture has fallen well behind the sound (the decoder can't keep up: a still picture,
// the sound going on); the caller can pause and let it decode ahead (lv_video_queued of _queue_cap).
int lv_video_lagging(LvVideo *v);
int lv_video_queued(const LvVideo *v);
int lv_video_queue_cap(void);
int lv_video_pool_trim(void); // (the frames kept between videos let go, when none is playing: 1 if any were)
// How the player lets go of its textures: the app sets this to free them after the frame that may
// still draw them (by default: wait for the GPU, then free).
extern void (*lv_video_release_texture)(vita2d_texture *t);
