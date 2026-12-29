// The Episodes page's shows. What there is comes from databases: hentaidb.xyz's whole catalogue (names, posters,
// genres, how many episodes, what's new and what's popular), and for a show that's looked at, AniList (its adult
// anime: the wide picture, the score, the story), or HentaiMama's search if AniList hasn't got it. The episodes
// themselves are looked for by the show's name on the video sites. What a site calls an episode is only an address or
// a line of text, so one's taken only when its name is nearly the same. No network and no files here: what to ask,
// and what the answer says.
#pragma once
#include "booru.h"
#include <stddef.h>

typedef struct {
#define LV_SHOW_NEVER (-1)
  int id;                 // (the database's own; 0: not found; LV_SHOW_NEVER: it carries a never-shown word)
  int year, episodes, score; // (score: of 100. 0: not known)
  char title[128];        // (in Latin letters or in English, whichever the site has it in)
  char genres[80];        // (three at most, " · " between)
  char poster[200];       // (2:3)
  char banner[200];       // (a wide one; "" for many)
  char alt[320];          // (its other names, "|" between: the English one, or the one in Latin letters, then those it's known by besides)
  char story[440];        // (as much of it as fits, whole words)
  char site[120];         // (its own website, where that names its logo: logos.h; "" for most)
} LvShow;

#ifndef LV_ANILIST // (another one while testing)
#define LV_ANILIST "https://graphql.anilist.co"
#define LV_HMAMA "https://hentaimama.io"
#define LV_HDB "https://hentaidb.xyz"
#define LV_SHOWS_FROM "https://"
#define LV_HSTREAM "https://hstream.moe"
#define LV_HOCEAN "https://hentaiocean.com"
#define LV_HWORLD "https://hentaiworld.tv"
#define LV_HPLAY "https://hentaiplay.net"
#endif
#define LV_SHOWS_AT_ONCE 6 // (in one question)

// "Some Show Episode 3 English Subbed" -> "some show", *ep 3 (0: it says none; a bare number at its end is one
// only with `bare`). 0: nothing's left to look for.
int lv_show_key(const char *title, int bare, char *key, size_t cap, int *ep);
// A video's name in two, for a card: the show, as it's written, without the file's ending and what's said of the file;
// and which episode it is (0: it doesn't say)
int lv_show_split(const char *name, char *show, size_t cap);
// How alike two names are, 0 to 1; from LV_SHOW_SAME on they're taken for the same show
#define LV_SHOW_SAME 0.84f
float lv_show_alike(const char *a, const char *b);
// The question for n shows (the body of a POST, JSON); 0: no room
size_t lv_anilist_ask(char *out, size_t cap, const char *const *keys, int n);
// Its answer: out[k] for keys[k]. 0; -1: it isn't an answer (nothing's said of any of them)
int lv_anilist_read(const char *text, size_t len, const char *const *keys, int n, LvShow *out);
// The same of one show, from HentaiMama's search (a page)
void lv_hmama_show_url(char *out, size_t cap, const char *key);
int lv_hmama_show_read(const char *html, const char *key, LvShow *out);
// hentaidb.xyz's catalogue: its address, from the front page (0, or -1); made small (malloc'd; NULL: it isn't one)
int lv_hdb_cat(const char *html, char *url, size_t cap);
char *lv_hdb_pack(const char *js, int *count);
// The catalogue's shows, one each, out of what lv_hdb_pack made (taken apart in place: they point into it), without
// those that are never to be shown. How many; *out malloc'd
#define LV_SECTIONS 16
extern const struct LvSection { const char *name, *tag; } LV_SECTION[LV_SECTIONS]; // (the categories with a row and a tab of their own; the page can be narrowed to any)
typedef struct {
  const char *title, *slug, *genres, *poster; // (poster: its path there, "" for none: lv_cat_poster)
  short year, episodes;                       // (0: not known)
  short rank, days;                           // (how popular, 0 the most; how long ago it came out, or into the catalogue, as that was made, 0 not known)
  short secs;                                 // (how long the longest of its episodes there is, in seconds, 0 not known)
  const short *tag; short ntags;              // (its categories, all of them: places in LvCatTags)
  // (a comic's, besides: comics.h. alt: its other names, a line each; by: who made it; src: whose it is, 0 the database's,
  //  else the source's number, from 1; land: where from, "KR"; going: 1 there's more to come, 2 it's done)
  const char *alt, *banner, *story, *by;
  const char *logo; // (a comic's: the page that names its logo, logos.h; NULL or "": none known)
  short score, src;
  char land[3], going;
} LvCatShow;
typedef struct { const char **name; int n; short *of; } LvCatTags; // (every category's name, pointing into the pack; of: what LvCatShow.tag points into)
int lv_cat_split(char *pack, LvCatShow **out, LvCatTags *tags);
void lv_cat_tags_free(LvCatTags *tags);
int lv_cat_has(const LvCatShow *s, int tag);
int lv_cat_soon(const LvCatShow *s); // (1: it isn't out yet, there's a trailer of it at most)
void lv_cat_poster(const LvCatShow *s, int width, char *out, size_t cap); // (width: 160, 320 or 480)
// Those whose names have these words in them, the likeliest first: their places in s
int lv_cat_search(const LvCatShow *s, int n, const char *words, int *out, int most);

// ----- its episodes, on a video site -----
// What to search a site for: the show's name, then less of it. 0: that's all of them
int lv_show_words(const char *title, int nth, char *out, size_t cap);
// (all there is to search for, one after another, the likeliest first: its names in full, then parts of them; each once)
int lv_show_search(const char *title, const char *alts, int k, char *out, size_t cap);
#define LV_SHOW_ASKS 4 // (as many of them as a source is asked for: of 562 asked for after those, one found a show)
// What a source is worth among the others: how fast it is, times how much of the catalogue it has (has: of 100; 0: not
// known). ms: its answer; kbps: its video, KB a second, 0 where there's none to it (comics); below 0: it didn't
// answer, or gave no video. 0: last of all; 1: not measured yet, after those that were
int lv_source_worth(int ms, int kbps, int has);
// Of an episode's sources, which goes first (the lowest; among equals their own order): 0 it plays at once and has less than 1080 lines, or it isn't
// known how many; 1 it's 1080p or more: heavy going for the Vita, and longer to come (or its file didn't come when it was looked at); 2 a torrent that has to be fetched first; 3 its file's gone; 4 it's dubbed: never
// taken, unless it's chosen by hand.
// others: what the show's other episodes from there are, where this one isn't known: 1 they're 1080p, 0 they aren't, or nobody knows
enum { LV_EP_GOOD, LV_EP_BIG, LV_EP_LATE, LV_EP_GONE, LV_EP_DUB, LV_EP_BRIEF };
#define LV_BRIEF 170 // (seconds: a video under an episode's name that's no longer than this is its trailer)
static inline int lv_post_brief(const LvPost *p) { return p->brief || (p->duration > 0 && p->duration < LV_BRIEF); }
int lv_episode_rank(const LvPost *p, int others);
// Its name or its page's says it's dubbed. (Where nothing does, its file may: LvPost.dub, lv_lang_dub. December 2026, listened to: of
// 194 of Hentai Moon's 2 were dubbed, in Russian, and both files say so; the ones in English were made in it)
int lv_dub_named(const LvPost *p);
// The k-th of the names in a list with "|" between. 0: there are no more
int lv_alt_name(const char *alts, int k, char *out, size_t cap);
// Of a site's answer, the show's episodes, in order, each once, moved to the front (the others freed); ep: which each is.
// alt: its other names, "|" between, or NULL
int lv_show_episodes(const char *title, const char *alt, LvPost *p, int n, int *ep);
// HentaiMama is asked for the show, then its page read (lv_hmama_episodes): that page's address. 0, or -1
int lv_hmama_show_page(const char *html, const char *title, const char *alt, char *url, size_t cap);
// ----- its pictures, where neither the catalogue nor AniList has a good one -----
// Only pictures are taken from these: hstream.moe (a still of every episode, 960x540, and an upright cover, at an address
// made of the show's name there), HentaiOcean (the same, a still of every episode, up to 1920x1080: it has the newest first),
// HentaiWorld (1280x720) and HentaiPlay (704x400), and a show's page on HentaiMama. Each site's own list of what it has is
// read now and then, so that nothing's asked of a site for a show it hasn't got. (December 2026: of the 48 newest shows
// 13 had a wide picture by AniList and hstream.moe, 9 more by HentaiMama; with these 37 have one. Of the 57 most popular 56)
// Such a list (a sitemap), made small: "name episodes" a line, episodes a bit each, the first the lowest (0: it doesn't say);
// and, where the list says it, the address of its first episode's still. malloc'd; NULL: it isn't one, or there's no memory
char *lv_pics_pack(const char *xml, int *count);
int lv_pics_own(const char *pack, const char *name, char *out, size_t cap); // (that address, of the one lv_pics_find found. 0: none)
// A show in it, by its name in its address (slug) or by its names (alt: "|" between, or NULL). 1, its name there and its episodes
int lv_pics_find(const char *pack, const char *slug, const char *title, const char *alt, char *name, size_t cap, unsigned *eps);
enum { LV_PIC_WIDE, LV_PIC_TALL, LV_PIC_PAGE, LV_PIC_OCEAN }; // (a still of an episode; its cover; HentaiMama's page of it; a still by HentaiOcean, ep 0: the one it has)
void lv_pics_url(int what, const char *name, int ep, char *out, size_t cap); // ("" if it won't fit)
// Out of a show's page on HentaiMama: an episode's still, and its poster ("" for either that isn't there). How wide they are, only they say
void lv_pics_hmama(const char *html, char *wide, size_t wcap, char *tall, size_t tcap);
typedef struct {
  char name[96];   // (on hstream.moe or, ocean, on HentaiOcean; "": on neither)
  unsigned eps;
  char wide[200];  // ("": none)
  short ww;        // (how wide that one is; 0: 960)
  char tall[200];
  char ocean;
} LvShowPics;
void lv_pics_line(char *out, size_t cap, const char *key, const LvShowPics *p, int day);
int lv_pics_unline(const char *line, char *key, size_t cap, LvShowPics *p, int *day); // (0: not one)
// ----- an episode's own still -----
// What a video site's pictures of its episodes are (its name): 2 stills, wide and large enough for a card (320 to 1280 across), 1 small ones, or it
// isn't known, 0 upright posters, or none at all. (December 2026, measured on up to nine shows of each)
int lv_still_worth(const char *site);
// Those a show's episodes had, kept for its page the next time: a show a line, "slug\tep address\tep address", the last one looked at first.
// put: all of them with these in (malloc'd, NULL: no memory), `most` shows at most; show: that one's line alone (malloc'd; NULL: none); get: 1 and it's in out
typedef struct { int ep; const char *url; } LvStill;
char *lv_stills_put(const char *all, const char *slug, const LvStill *s, int n, int most);
char *lv_stills_show(const char *all, const char *slug);
int lv_stills_get(const char *all, const char *slug, int ep, char *out, size_t cap);
// One a line, as they're kept on the card (day: when it was asked for)
void lv_show_line(char *out, size_t cap, const char *key, const LvShow *s, int day);
int lv_show_unline(const char *line, char *key, size_t cap, LvShow *s, int *day); // (0: not one)
