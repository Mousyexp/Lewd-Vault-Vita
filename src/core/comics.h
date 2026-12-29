// The Comics page's titles. They come from a database, AniList's adult manga and webtoons: what's asked for is what's
// looked at (the page's rows in two questions, a section's next page, a search), nothing else. Their chapters are
// looked for by name on the comic sites (manga.h). What a site has that the database hasn't, galleries above all, has
// rows of its own on the same page: a site's book is an entry like any other here. No network and no files: what to
// ask, and what the answer says.
#pragma once
#include "manga.h"
#include "shows.h"
#include "smap.h"
#include <stddef.h>

// ----- what's asked -----
enum { LV_CQ_TREND, LV_CQ_NEW, LV_CQ_POP, LV_CQ_TOP, // (the rows and sections there always are)
       LV_CQ_FIND,  // (word: what's looked for)
       LV_CQ_TAG,   // (word: a category, by its name)
       LV_CQ_IDS,   // (word: "12,34,56": those, whatever they are. A favourite's details)
       LV_CQ_SECT };// (+ k: LV_CSECT[k])
#define LV_CSECTS 14
extern const struct LvCSect { const char *name, *genre, *tag, *land; } LV_CSECT[LV_CSECTS];
typedef struct { int what; const char *word; int page, most; } LvComicAsk; // (page from 1; most: a page's, up to 50)
#define LV_CROWS 9 // (in one question)
// The body of the POST for LV_ANILIST; tags: the names of all its categories too. today: 20261226. 0: no room
size_t lv_comics_ask(char *out, size_t cap, const LvComicAsk *q, int n, int tags, int today);
// Its answer, made small: the text that's kept on the card (malloc'd; NULL: it isn't one). *count: how many comics
char *lv_comics_pack(const char *json, size_t len, const LvComicAsk *q, int n, int *count);
// A site's books, as the same: a row of its own (code), none that's never to be shown, none made by AI
char *lv_comics_books(int src, int code, const LvBook *b, int n, int more);
// A gallery's title without who made it and what kind of file it is, the English one of two:
// "(C99) [Studio (Artist)] Its Name | In English Ch. 1-3 [English] [Digital]" -> "In English Ch. 1-3". (A row's tile has little
// room; the whole of it is kept as the comic's other name)
void lv_comic_short(const char *title, char *out, size_t cap);
int lv_comic_book_ok(const LvBook *b); // (0: never to be shown, or made by AI)
// Its wide picture: AniList's banner; for one that has none, its publisher's own page with this after it (LvCatShow.banner):
// the page names the picture (lv_wide_of; 0: it doesn't), 720x330 to 1200x600. (December 2026: of the 50 trending comics 28 have a
// banner, and with these 43 a wide picture; of the 50 from Korea 27 and 46; of the 50 most popular 47 have the banner)
#define LV_WIDE_OF "#wide"
int lv_comic_page(const char *url);
int lv_wide_of(const char *html, char *out, size_t cap);
#define LV_CROW_SRC 1000 // (+ the source: that row's code)
// The comics two sites show large on their front pages, each with a wide picture made for that (December 2026: Omega Scans 5,
// 2160x800, and MangaDistrict 10, 1608x322 to 3000x1600; neither names it on the comic's own page)
typedef struct { int src; char id[200], title[200], page[260], poster[400], banner[600], story[640]; } LvFront; // (page: the comic's own, which names its cover, lv_wide_of; poster: none yet)
#define LV_FRONTS 2
extern const struct LvFrontOf { int src; const char *url; } LV_FRONT[LV_FRONTS];
int lv_comics_front(int src, const char *html, LvFront *out, int cap); // (how many it shows)
char *lv_comics_fronts(int code, const LvFront *f, int n);             // (as a row, one of each site's in turn; those without a cover left out)
int lv_comics_poster(const char *pack, const char *slug, char *out, size_t cap); // (a comic's cover in what's kept of such a row; 0: it isn't there)
// Those of which no more than that is known (a favourite's line), until the database says the rest: as one row
typedef struct { const char *slug, *title, *poster; } LvComicName;
char *lv_comics_names(int code, const LvComicName *v, int n);
#define LV_NAME_ONLY 3  // (LvCatShow.going, then)
#define LV_NAME_NEVER 4 // (the same: it's been asked for since, and it isn't one that's shown)

// ----- what came: LvCatShow, with a comic's own fields -----
typedef struct { int code, more, n; int *at; } LvComicRow; // (code: what it was asked with, LV_CROW_SRC + …; at: places in l)
typedef struct {
  char *pack;       // (what the entries point into)
  LvCatShow *l; int n;
  LvCatTags tags; int nof;
  LvComicRow row[LV_CROWS]; int nrow;
  int *ats;
} LvComics;
int lv_comics_split(char *pack, LvComics *out); // (pack is taken, and changed. How many; 0: nothing, and all let go of)
void lv_comics_free(LvComics *c);

// All that has come so far, each once: a comic keeps its place as long as the pool's there
typedef struct {
  LvCatShow *l; int n, cap;
  LvCatTags tags; int tagcap;
  SMap at, tagat;              // (by its slug, by a category's name)
  void **mem; int nmem, memcap; // (what it all points into)
} LvComicPool;
int lv_pool_take(LvComicPool *p, LvComics *c); // (c's rows' places are the pool's then, and the rest of it is let go of. 0; -1: no memory, nothing taken)
int lv_pool_find(const LvComicPool *p, const char *slug); // (-1: it isn't there)
int lv_pool_known(const LvComicPool *p, const char *title); // (a site's series, by its title there: the database's comic of that very name, or -1)
void lv_pool_free(LvComicPool *p);

// ----- the same comic, on a site -----
// How surely a book's this comic, 0 to 1, by any of its names (LV_SHOW_SAME and more: it is). gallery: a title with who
// made it, both names and the chapters in it; the comic's name is at one's beginning, then
float lv_comic_like(const LvCatShow *c, const char *title, int gallery);
// What to search a site for, the first, then others if that found nothing. 0: that's all
int lv_comic_words(const LvCatShow *c, int nth, char *out, size_t cap);
int lv_comic_raw(const char *title); // (not in English: "... Raw")
float lv_chapter_no(const char *label); // ("Chapter 12.5: …" -> 12.5; -1: it doesn't say)
