// One picture out of a video that's somewhere else, without fetching the video: its header, then the one picture at about a
// third of it (a keyframe: it needs no other), some hundred KB in all. For episodes none of whose sources has a picture of
// that very one: they all showed the show's poster. (screens/episodes.c; tests/shot_test.c)
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "image.h"

typedef struct {
  long (*part)(void *u, int64_t at, void *b, size_t n); // n bytes from there on: how many came, below 0: none
  void *u;
  volatile int *stop;  // (or NULL)
  int64_t most;        // no more of it than that in all, bytes
  int whole;           // (it's a piece of one, a few seconds: its first picture will do)
  int64_t took;        // (what it came to)
  int asks;
} LvShotOf;

// w x h of it, cut to that shape: 0 and out->rgba is the caller's; -1: it can't be read, or is too large for a processor
int lv_shot(LvShotOf *of, int w, int h, LvPixels *out);
// Whether there's something to see on it: not one that's all black, or all one colour
int lv_shot_shows(const LvPixels *p);
// What a picture looks like, in 64 bits: two that differ in no more than LV_LIKE of them are the same picture, whatever size or
// quality each has come in
#define LV_LIKE 5
uint64_t lv_look_of(const LvPixels *p);
static inline int lv_look_far(uint64_t a, uint64_t b) { return __builtin_popcountll(a ^ b); }
