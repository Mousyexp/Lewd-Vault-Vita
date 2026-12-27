// A video's moving preview as it's kept on the memory card (app/loops.c): some seconds of it in small pictures, the way
// the GPU reads them (blocks.h).
// They go in parts, as many to a part as fit a texture of LV_LEAF by LV_LEAF pixels, so that it can move as soon as the
// first is read. A part's first picture is whole; of the others only the blocks that aren't as in the one before (a bit
// for each says which): a third to a half of what they'd take. What's in it stands at the file's end, so that it's
// written straight through, encrypted as it goes if there's a key (lvcrypt.h).
#pragma once
#include <stdint.h>
#include "../core/lvcrypt.h"

enum { LV_LEAF = 1024, LV_LEAF_BYTES = LV_LEAF * LV_LEAF / 2, LV_REEL_MOST = 372, LV_REEL_PARTS = 62, LV_REEL_LOOK = 16 };
typedef struct {
  int cw, ch;                    // (a picture's size, in fours)
  int n, ms;                     // (how many, and how long they last together, in the video's time)
  int whole;                     // (that's all of the video: from its end it goes on at its start)
  int vw, vh;                    // (the video's own size; 0: it isn't known)
  uint16_t at[LV_REEL_MOST + 1]; // (when each begins, from the first one on, in ms; the last: ms)
  uint8_t look[LV_REEL_MOST][LV_REEL_LOOK]; // (each one's light in four by four fields: which two are alike enough to go from one to the other)
} LvReel;
static inline int lv_reel_cols(int cw) { return LV_LEAF / cw; }
static inline int lv_reel_per(int cw, int ch) { return (LV_LEAF / cw) * (LV_LEAF / ch); } // (pictures to a part)

typedef struct LvReelOut LvReelOut;
LvReelOut *lv_reel_new(const char *path, const uint8_t *key, int cw, int ch); // (NULL: it can't be written there)
void lv_reel_add(LvReelOut *o, const uint8_t *blocks, const uint8_t *changed); // (the next picture, as lv_look_next left it)
int lv_reel_end(LvReelOut *o, const LvReel *r); // (0: it's there, under its name. r NULL: given up. What it wrote is gone then, or when anything went wrong)

typedef struct { LvFile f; LvReel r; int parts; uint32_t from[LV_REEL_PARTS + 1]; } LvReelIn;
int lv_reel_open(LvReelIn *i, const char *path, const uint8_t *key); // (0: open; -1: not there, or nothing of ours)
uint8_t *lv_reel_part(LvReelIn *i, int part, size_t *n);             // (malloc'd; NULL: no memory, or it can't be read)
// The next picture of a part, from *at on, onto `blocks`, where the one before is (first: it's the part's first). 0: there's something wrong with it
int lv_reel_next(const uint8_t **at, const uint8_t *end, int first, uint8_t *blocks, int cw, int ch);
void lv_reel_close(LvReelIn *i);
