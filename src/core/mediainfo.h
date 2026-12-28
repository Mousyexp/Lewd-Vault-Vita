#pragma once
#include <stddef.h>
#include <stdint.h>
// A video's length in seconds and its picture's size, as it's seen (one filmed upright: taller than wide), from its
// header (MP4/M4V/MOV: the movie's and its tracks'; WebM/MKV: the segment's info and tracks), without decoding it.
// Each 0 when it isn't said. 1: any of it is. A few small reads, wherever the header is.
typedef struct { double secs; int w, h; } LvMedia;
typedef long (*LvMediaRead)(void *u, int64_t at, void *b, size_t n); // (that many bytes from there: how many came, below 0: none)
int lv_media_facts(LvMediaRead read, void *u, int64_t size, LvMedia *m);
// The same, for a file that's far away (on a site): asked for in pieces of LV_MEDIA_PIECE, two or three of them, instead of
// a few bytes at a time. How long the file is needn't be known
#define LV_MEDIA_PIECE 16384
int lv_media_facts_far(LvMediaRead read, void *u, LvMedia *m);
int lv_media_facts_mem(const unsigned char *b, size_t n, LvMedia *m);
int lv_media_facts_file(const char *path, LvMedia *m);
