// The Movie Database: a show's logo looked up there by its name, with the key of whoever uses the app (typed in under Settings,
// or sent from the phone page; there's none in the app). It's sent to api.themoviedb.org and nowhere else.
// No network here, but for lv_tmdb_check: what to ask, and what the answer says. Asked is only for what the catalogue lets
// through, taken is only what bears exactly one of its names, is animated, and has nothing in its own names that's never shown.
#pragma once
#include <stddef.h>
#include "net.h"

// What a logo that's to be looked up is asked by: "tmdb:<year, 0: not known>|<name>|<another>..."
#define LV_TMDB "tmdb:"
#define LV_TMDB_KEY 512
int lv_tmdb_fits(const char *key); // (1: the short key, 32 figures and letters of a to f; 2: the long one, a "read access token"; 0: neither)
// The search by its nth name (two at most): what comes after the API's address. 0: there's no such name
int lv_tmdb_search(const char *of, int nth, char *path, size_t cap);
// The one it is, out of that search's answer: where its logos are listed. 0: none is
int lv_tmdb_pick(const char *json, size_t n, const char *of, char *path, size_t cap);
// The best of those: in English, else in any letters, else as its maker has it. Its address; 0: there's none
int lv_tmdb_logo(const char *json, size_t n, char *url, size_t cap);
// The address to ask, the short key in it; and what goes along with it, the long one ("" for the short)
void lv_tmdb_url(const char *path, const char *key, char *url, size_t cap);
void lv_tmdb_auth(const char *key, char *header, size_t cap);
// Whether the key's good: 1; 0: it isn't taken; -1: it couldn't be asked (*err)
int lv_tmdb_check(LvHttp *h, const char *key, volatile int *cancel, const char **err);
