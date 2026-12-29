#pragma once
#include <stddef.h>
#include <stdint.h>
#include <strings.h>
// A video's length in seconds and its picture's size, as it's seen (one filmed upright: taller than wide), from its
// header (MP4/M4V/MOV: the movie's and its tracks'; WebM/MKV: the segment's info and tracks), without decoding it.
// Each 0 when it isn't said. 1: any of it is. A few small reads, wherever the header is.
typedef struct { double secs; int w, h; char lang[4]; } LvMedia; // (lang: its sound's language as its track says it, "jpn", "rus"; Japanese if any of several is. "": not said)
typedef long (*LvMediaRead)(void *u, int64_t at, void *b, size_t n); // (that many bytes from there: how many came, below 0: none)
int lv_media_facts(LvMediaRead read, void *u, int64_t size, LvMedia *m);
// The same, for a file that's far away (on a site): asked for in pieces of LV_MEDIA_PIECE, two or three of them, instead of
// a few bytes at a time. How long the file is needn't be known
#define LV_MEDIA_PIECE 16384
int lv_media_facts_far(LvMediaRead read, void *u, LvMedia *m);
int lv_media_facts_mem(const unsigned char *b, size_t n, LvMedia *m);
int lv_media_facts_file(const char *path, LvMedia *m);
// Japanese, by any of the ways it's written; and a language a Japanese video is only in when it's dubbed. "eng" isn't one: most
// that say so are Japanese all the same, whoever made the file never having said otherwise
static inline int lv_lang_japanese(const char *l) { return l && (!strncasecmp(l, "jpn", 3) || !strncasecmp(l, "jap", 3) || (!strncasecmp(l, "ja", 2) && (!l[2] || l[2] == '-'))); }
int lv_lang_dub(const char *lang);
