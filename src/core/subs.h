// A video's subtitles, a text file of their own beside it: ASS (hstream.moe) and WebVTT (hentaverse.com), and SRT, which is
// all but the same as that. Read into lines with their times; how they look is left to who draws them.
#pragma once
#include <stddef.h>

typedef struct { int from, to; const char *text; int top; } LvSub; // (ms; its rows with '\n' between; top: at the head of the picture)
typedef struct { LvSub *l; int n, longest; char *all; } LvSubs;    // (in order of when they begin; longest: how long the longest is there, ms)

LvSubs *lv_subs_read(const char *text, size_t n); // NULL: there's none in it, or no memory
void lv_subs_free(LvSubs *s);
int lv_subs_at(const LvSubs *s, int ms, int *l, int most); // (which are there then: how many, the first to begin first)

int lv_subs_may(const char *page);                             // (1: a page of a site that has them)
int lv_subs_url(const char *file, char *out, size_t cap);      // where they lie, by where the video itself does. 0: they don't
