// A video its site sends in pieces (HLS): an address that ends in .m3u8 is a list, of its sizes or of its pieces, each a few
// seconds of MPEG-TS, with its sound in pieces of its own or not, under a key the list itself names or not (AES-128).
//
// Here they're one long file. What each piece comes to isn't known before it's here, so each has a place in it that's wide
// enough for more than it can be, and what it leaves over is filled with the empty packets the format has for that. They cost
// nothing: they're made as they're read (lv_hls_empty), not kept. So from the start on it's known how long the file is, where
// in it each second lies, and any piece can come first. The sound is put between the pictures it goes with as its piece comes.
// (stream.c fetches them; nothing here touches the network or the card.)
#pragma once
#include <stddef.h>
#include <stdint.h>

int lv_hls_is(const char *url); // (its address says so)
// Of a list of sizes the one to take: the biggest no taller than `most` that the Vita's hardware decodes, else the smallest,
// and its sound where that's apart (the original before any dub; "": it's in there). 1; 0: this is a list of pieces already;
// -1: it's no list, or there's none to take. *rate: what it says a second of it takes at most, in bits (0: nothing)
int lv_hls_pick(const char *txt, const char *url, int most, char *pics, char *sound, size_t cap, int *rate);

typedef struct LvHls LvHls;
// From its pictures' list and its sound's (sound NULL: it's with the pictures), each with its address. NULL: *why
LvHls *lv_hls_new(const char *pics, const char *pics_url, const char *sound, const char *sound_url, int rate, const char **why);
void lv_hls_free(LvHls *h);
int64_t lv_hls_ms(const LvHls *h);            // how long it is
int lv_hls_places(const LvHls *h);            // how many places there are: one for each piece of its pictures
int64_t lv_hls_from(const LvHls *h, int k);   // where in the file place k begins (the one after the last: how long the file is)
int64_t lv_hls_at(const LvHls *h, int k);     // and at what time of it (ms)
int lv_hls_of(const LvHls *h, int64_t pos);   // the place that byte's in
int lv_hls_when(const LvHls *h, int64_t ms);  // the place that's played then
#define LV_HLS_SNDS 16                        // (no place takes more than that many)
int lv_hls_sounds(const LvHls *h, int k, int *first); // which pieces of the sound place k takes: so many from *first on (0: its sound is with its pictures)
int lv_hls_same(const LvHls *a, const LvHls *b); // (the same places: read again, its addresses new)

int lv_hls_url(const LvHls *h, int sound, int i, char *out, size_t cap); // a piece's address: 1, or 0: it has none
const char *lv_hls_locked(const LvHls *h, int sound, int i); // and its key's (NULL: it has none)
// A piece as it came: opened with its key (16 bytes; NULL: it needs none) where it is, *n what's left of it. 0; -1: it's something else
int lv_hls_open(const LvHls *h, int sound, int i, const uint8_t *key, uint8_t *b, size_t *n);
// Place k: its pictures' piece and those of its sound, in order, into one (malloc'd, no longer than its place). 0; -1 no
// memory, -2 it makes no sense, or it's more than its place is wide
int lv_hls_make(const LvHls *h, int k, const uint8_t *pics, size_t n, const uint8_t *const *snd, const size_t *sn, uint8_t **out, size_t *on);
void lv_hls_empty(uint8_t *b, int64_t pos, int n); // (what's in the file from pos on where a place isn't filled)
