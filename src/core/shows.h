// The shows behind an episode site's videos: a poster, a banner, the proper title, the year and the score from
// databases of them. hentaidb.xyz's whole catalogue is kept and looked through here; AniList (its adult anime, several
// shows in one question) has the wide pictures and the scores; HentaiMama's search is for those neither has. What a site calls an episode is only an address or a line of text, so a show is taken only when
// its name is nearly the same as one the database gives it. No network and no files here: what to ask, and
// what the answer says.
#pragma once
#include <stddef.h>

typedef struct {
#define LV_SHOW_NEVER (-1)
  int id;                 // (the database's own; 0: not found; LV_SHOW_NEVER: it carries a never-shown word)
  int year, episodes, score; // (score: of 100. 0: not known)
  char title[128];        // (in Latin letters or in English, whichever the site has it in)
  char genres[80];        // (three at most, " · " between)
  char poster[200];       // (2:3)
  char banner[200];       // (a wide one; "" for many)
} LvShow;

#ifndef LV_ANILIST // (another one while testing)
#define LV_ANILIST "https://graphql.anilist.co"
#define LV_HMAMA "https://hentaimama.io"
#define LV_HDB "https://hentaidb.xyz"
#define LV_SHOWS_FROM "https://"
#endif
#define LV_SHOWS_AT_ONCE 6 // (in one question)

// "Some Show Episode 3 English Subbed" -> "some show", *ep 3 (0: it says none; a bare number at its end is one
// only with `bare`). 0: nothing's left to look for.
int lv_show_key(const char *title, int bare, char *key, size_t cap, int *ep);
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
// hentaidb.xyz's catalogue: its address, from the front page (0, or -1); made small (malloc'd; NULL: it isn't one); a show in that
int lv_hdb_cat(const char *html, char *url, size_t cap);
char *lv_hdb_pack(const char *js, int *count);
void lv_hdb_find(const char *pack, const char *key, LvShow *out);
void lv_show_join(LvShow *a, const LvShow *b); // (b's banner and score, and whatever else a hasn't got)
// One a line, as they're kept on the card (day: when it was asked for)
void lv_show_line(char *out, size_t cap, const char *key, const LvShow *s, int day);
int lv_show_unline(const char *line, char *key, size_t cap, LvShow *s, int *day); // (0: not one)
