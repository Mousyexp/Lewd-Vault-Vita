// A video that's more than the Vita can decode in time (4K, HEVC in full HD, sixty big pictures a second), made
// into one that isn't: decoded once, as fast as that goes, each picture made as big as the screen shows it, and put
// down again as MPEG-4, of which one takes the processor less than ten milliseconds. Its sound is copied as it is.
// It's played while it's still being made, as a download is while it comes (video.h, LvGrow): from when the rest of
// it will be made in time.
#pragma once
#include "pace.h"
#include "spare.h"
#include "video.h"

typedef struct LvReady LvReady;
// Begun, on a thread of its own: of the file at `path` (key: its vault's, NULL none; in: it's a download still
// coming, and `path` its file) into `to`, encrypted when to_key is there. load: what decoding it takes, and how long
// it is (pace.h). NULL: it can't be
LvReady *lv_ready_start(const char *path, const uint8_t *key, LvGrow *in, const char *to, const uint8_t *to_key, const LvLoad *load);
LvGrow *lv_ready_grow(LvReady *r); // (what's made so far, for the player)
int lv_ready_first(LvReady *r, int ms); // (its first picture waited for, ms at most: 1 it's there, 0 not yet, below 0 it can't be made)
int lv_ready_share(const LvReady *r);  // (how much of it is made, in percent)
// It's no longer wanted: 0 its thread is still busy, asked again later; else it's gone: 2 with all of it at `to`, 1 with nothing there
int lv_ready_stop(LvReady *r, int ms);

// ---- what a video is like to decode, for the player and the maker alike ----
struct AVCodecContext;
struct AVCodecParameters;
struct AVFormatContext;
struct AVFrame;
struct LvPlanes;
// A file's streams, its reader set already (*f's pb): from its header alone where that says it all (MP4, MKV, WebM, AVI), else
// from its first second too (MPEG, TS, FLV). < 0: FFmpeg's error, *f is gone
int lv_ready_streams(struct AVFormatContext **f);
void lv_ready_spares(LvSpare *s, const struct AVCodecParameters *cp);    // (spare.h, for one like this)
int lv_ready_lowres(const struct AVCodecParameters *cp);                 // (how often it's halved as it's decoded: AVCodecContext's lowres)
int lv_ready_planes(const struct AVFrame *f, struct LvPlanes *s);        // (whether less.h can read it; then, its planes)
double lv_ready_eased(const struct AVCodecParameters *cp);               // (LvLoad's eased)
size_t lv_ready_each(const struct AVCodecParameters *cp);                // (what one of its pictures takes in the decoder's memory, bytes)
void lv_ready_threads(struct AVCodecContext *x, const struct AVCodecParameters *cp, int lean); // (how many of its pictures are decoded at a time: as many as there's memory for; lean: one)
