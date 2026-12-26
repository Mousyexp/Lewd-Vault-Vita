// What the readers of the databases' answers share (they're in shows.c; comics.c uses them too): a name made plain and
// looked at word by word, text put where there's room for it, and what's never to be shown.
#pragma once
#include <stddef.h>

// A name in plain small letters, one space between its words: accents dropped, an apostrophe gone, anything else
// a space ("Shōjo's×Ramune!" -> "shojos ramune")
void lv_name_plain(const char *s, char *out, size_t cap);
int lv_name_has(const char *plain, const char *const *words); // (any of these words in it; the list ends with NULL)
int lv_name_num(const char *w, size_t n);                     // (a word that's a number, three figures at most)
float lv_names_near(const char *a, const char *b, int longer); // (how alike two names are, 0 to 1. longer: the one with a subtitle and the one without are the same)
// Text cut to the room there is, never inside a letter, no tab or line end in it (what's kept has a line each, tabs between)
void lv_text_put(char *out, size_t cap, const char *s);
void lv_text_url(char *out, size_t cap, const char *s);        // (an address, or "" for what isn't one)
void lv_text_story(char *out, size_t cap, const char *s);      // (its tags and line ends out, who wrote it left off, cut after a whole word)
void lv_text_genre(char *out, size_t cap, const char *g, int *n); // (one more of them, three at most, " · " between)
// Never to be shown: a name or a tag; a story in sentences. These pages are the app's own choice of what to offer, so
// they're stricter than a search
int lv_never_name(const char *s);
int lv_never_story(const char *s);
