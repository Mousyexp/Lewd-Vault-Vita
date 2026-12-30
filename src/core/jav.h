// The Episodes page's JAV part (cfg.jav: off unless it's asked for): whole films, each known by its code, "SSIS-100".
// Which there are comes from where they can be watched: Eporner's own search, by the studios' labels, most watched first. What each
// one is comes from its page on JAV Database: its name, who's in it, what kind it is, its cover. Nothing's shown before that page has
// been read: its genres are what the filter goes by (lv_jav_never). No network and no files here: what to ask, and what the answer says.
#pragma once
#include "shows.h"
#include <stddef.h>

#ifndef LV_JAVDB // (another one while testing)
#define LV_JAVDB "https://www.javdatabase.com"
#define LV_JAV_FILMS "https://www.eporner.com"
#endif
#define LV_JAV_CODE 16  // (room for a code)
#define LV_JAV_SHORT 1200 // (seconds: what's shorter is a piece of one)
#define LV_JAV_LABELS 24
extern const char *const LV_JAV_LABEL[LV_JAV_LABELS + 1];

// A code as it's written: "ssis 100", "[SSIS-00100]" -> "SSIS-100". The first in a line of text; 0: there's none
int lv_jav_code(const char *text, char *out);
int lv_jav_same(const char *text, const char *code); // (whether it names that very one, wherever it stands in it)
// Never to be shown: stricter than the rest of the app, as these are real people. A name, a genre, or several in one line
int lv_jav_never(const char *words);

// ----- which there are -----
typedef struct { char code[LV_JAV_CODE]; int views; } LvJavSeen;
void lv_jav_films_url(const char *words, int latest, char *out, size_t cap);
// (label: only this one's; NULL: any code). Those whole and allowed by their own words, each once. How many; -1: it isn't an answer
int lv_jav_films_read(const char *json, size_t len, const char *label, LvJavSeen *out, int most);
void lv_jav_find_url(const char *words, char *out, size_t cap); // (JAV Database's own search)
int lv_jav_find_read(const char *html, LvJavSeen *out, int most);

// ----- what each one is -----
typedef struct {
  char code[LV_JAV_CODE];
  char title[180], who[100], maker[48], genres[160]; // (who: "One, Another"; genres: "|" between)
  char cover[100];                                   // (its path there: the whole jacket, 800 x 538, the front at its right)
  int date, mins, rank, next;                        // (date: in days since 1970, 0 not known; rank: how much it's watched, 0 the most. next: its rank from the app's next start on, which is the one that's kept: nothing changes its place on a page that's been seen)
  signed char no;                                    // (1: never to be shown; 2: JAV Database hasn't got it, or no picture of it)
} LvJav;
void lv_jav_page_url(const char *code, char *out, size_t cap);
int lv_jav_page_read(const char *html, const char *code, LvJav *o); // (1: it's there, no says whether it's shown; 0: that isn't a film's page)
void lv_jav_line(const LvJav *j, char *out, size_t cap); // (as it's kept, a line)
int lv_jav_unline(const char *line, LvJav *j);
// Where one that has just come belongs: right behind the nearest that's watched more and has its place already. (list: which
// there are, the most watched first; at: this one's place in it. LV_JAV_STEP: how far apart they are, so there's room between)
#define LV_JAV_STEP 16
#define LV_JAV_LATE 26000 // (a rank of this and up, to 30000: behind all that were there, in whatever order they're put)
int lv_jav_place(const LvJavSeen *list, int at, const LvJav *known, int n);

// ----- among the catalogue's shows -----
// Their slug there is "jav/ssis-100". What lv_cat_split takes apart: the catalogue as it is (pack, or NULL), and these after it,
// their genres among its categories as "JAV: Nurse", all of them in "JAV". malloc'd; NULL: no memory
#define LV_JAV_SLUG "jav/"
#define LV_JAV_ALL "JAV"
#define LV_JSECTS 12
extern const struct LvSection LV_JSECT[LV_JSECTS]; // (a row each)
int lv_jav_is(const char *slug);
char *lv_jav_join(const char *pack, const LvJav *j, int n, int today);
void lv_jav_code_of(const char *slug, char *out); // ("jav/ssis-100" -> "SSIS-100")
// Its cover's front alone, small (for a card), or the whole jacket with where the front is said after it (LV_JAV_FRONT)
#define LV_JAV_FRONT "#lv-front"
void lv_jav_cover(const char *path, int width, char *out, size_t cap);

// ----- where it can be watched -----
// What a site's asked for it (0: this isn't one that has them), and of its answer those that are it, whole, moved to the front (the
// others freed)
int lv_jav_ask_url(const LvSite *s, const char *code, char *out, size_t cap);
// JAVGG (javgg.net): a page for each film, that names several players. The one the app goes by, abjav.xyz, says where the film is when
// it's asked, with no lock and no key: "<the film's page>#<its number there>" is what a post of it has for its page.
#define LV_JAVGG_API "https://abjav.xyz/api/stream"
#define LV_JAVGG_ID 40
int lv_javgg_id(const char *html, char *out, size_t cap);                        // (that number, from the film's page. 0: that player hasn't got it)
int lv_javgg_body(const char *page, char *out, size_t cap);                      // (what the player's asked with; page: as above. 0: there's no number)
int lv_javgg_file(const char *json, size_t len, char *out, size_t cap);          // (and where it says the film is. 0: nowhere)
#define LV_JAVGG_LISTS 4
void lv_javgg_list_url(int k, char *out, size_t cap);                            // (the most watched there this week and this month, and the newest)
int lv_javgg_list_read(const char *html, LvJavSeen *out, int most);
LvPost *lv_jav_ask_read(const LvSite *s, const char *text, size_t len, const char *code, int *n);
