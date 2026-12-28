// The beginnings of the videos on the Browser's cards, in memory: what their previews' first pictures are made from.
// Before, each video's own page was read whole, then its preview was asked for, onto the memory card, four videos at a time:
// two seconds and more until the first card moved. Here the page and the first few KB of the preview are asked for together,
// eight at once on connections that stay open, for all cards in sight and the next ones; nothing of it touches the card.
// The rest of a short one follows once every card has its beginning.
//
// Whether a video may be shown at all is said by its page, where its site tells its tags there only: lv_head_may. Nothing
// of one may be shown before that's 1.
#pragma once
#include "../core/net.h"
#include "video.h"

enum { LV_HEADS = 28 };
enum { LV_HEAD_NEVER = -1, LV_HEAD_ASKED, LV_HEAD_MAY };
typedef struct {
  uint64_t name;    // which video it is, never 0
  const char *page; // its page, said as where it's asked from (NULL: none)
  int read;         // 1: that has to say whether it may be shown, and is read for it (0: it may be)
  int kind;         // (the site's, for lv_heads_judge)
  const char *file; // its address (NULL: its page says)
  int64_t first;    // so much of it first
  int64_t most;     // and all of it, once lv_head_wanted says so, if it's no longer than that
} LvHeadWant;

// What a video's page says, read on one of the threads: 0 and its file's address in url, -2 it's never shown, -1 nothing.
// size: the video's width and height, if it says those too
extern int (*lv_heads_judge)(int kind, const char *html, char *url, size_t cap, int *size);
extern int (*lv_heads_memory)(size_t n); // 1 when there's memory for n bytes more
void lv_heads_main(volatile int *quit);  // a thread's whole life: two of them, please

// ---- one thread's (the drawing thread): none of these waits, not even for the threads' lock ----
int lv_head_find(uint64_t name);                  // its place, -1 it has none
int lv_head_ask(const LvHeadWant *w, int rank);   // the same, given one: -1 not just now
void lv_head_wanted(int k, int rank, int whole);  // (the lowest rank first; whole: the rest of it too, after everyone's first)
int lv_head_drop(int k);                          // no longer wanted: 1 once its place is free again. Until then: called again
int lv_head_may(int k);
int lv_head_bad(int k);                           // nothing comes of it, or it can't be read: its other way, then
const char *lv_head_url(int k);                   // its file's address, "" not known (yet)
int lv_head_size(int k, int *w, int *h);          // how big its page says it is (0: it doesn't, or hasn't been read)
int lv_head_ready(int k);                         // 1 its first bytes are here, 2 all of it is
int lv_head_long(int k);                          // it's longer than `most`: only its beginning can be had here
void lv_heads_stop(int how);                      // 1: nothing more is begun until 0; 2: what's on its way is let go of, too (a video is opened)

// ---- any thread ----
LvGrow *lv_head_grow(int k);                      // to be read by a player (video.h; its path: ""), while it has its place
void lv_head_spoilt(int k);                       // (a player couldn't make anything of it)
