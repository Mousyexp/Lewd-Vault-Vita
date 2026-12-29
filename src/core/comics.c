// See comics.h.
#include "comics.h"
#include "json.h"
#include "logos.h"
#include "names.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- never to be shown ----------
// The database's own tags leave a good deal unsaid, so beside the never-shown words anywhere in the app: nothing about a
// school, no age under 18, nobody called little or young. What may be about grown-ups or not ("student") needs something
// that says they are.
static const char *const NO[] = {"classmate", "classmates", "homeroom", "onnanoko", "shoujotachi", "imouto", "gakusei", "gakkou", "kyoushitsu", "nymphet", "nymphets", "kodomo", "mesugaki", "seifuku",
                                 "bukatsu", "iinchou", "sotsugyou", "chiisai", "chiisana", "nyuugaku", "tenkousei", "undergrad", "schoolmate", "schoolmates", "schooldays", "highschool", "highschooler", "highschoolers",
                                 "middleschool", "adolescent", "adolescents", "adolescence", "underclassman", "underclassmen", "upperclassman", "upperclassmen", "boyhood", "girlhood", "petite", "toddler", NULL};
static const char *const NO_IN[] = {" little girl", " little boy", " little sister", " little brother", " young girl", " young boy", " young teen", " class president", " class rep ", " onna no ko ", " otoko no ko ",
                                    " comic lo ", " coming of age ", " still a minor ", " legal age ", " of age ", " school ", " schools ", " 18th birthday ", NULL};
static const char *const DOUBT[] = {"student", "students", "freshman", "freshmen", "sophomore", "senpai", "kouhai", "sensei", "teacher", "teachers", "tutor", "tutors", "tutoring", "campus", "junior", "juniors", "youth", "youths", "youngest", "childlike", NULL};
static const char *const GROWN[] = {"college", "university", "universities", "engineering", "graduate", "office", "company", "wife", "wives", "husband", "married", "marriage", "divorced", "divorce", "widow", "milf", "milfs", "dilf",
                                    "coworker", "coworkers", "employee", "employees", "boss", "housewife", "housewives", "adult", "adults", "salaryman", "landlady", "mother", "mothers", "career", "military", "job", "work", "working", "thirties", "twenties", "businessman", "ceo", NULL};
static const char *const GROWN_TAG[] = {"Primarily Adult Cast", "MILF", "DILF", "Office Lady", "Office", "Work", "College", "Marriage", "Cohabitation", NULL};
static int is_one(const char *s, const char *const *l) { for (; *l; l++) if (!strcmp(s, *l)) return 1; return 0; }
static int holds(const char *t, const char *const *l) { // (t: plain words, a space at both ends)
  for (; *l; l++) if (strstr(t, *l)) return 1;
  return 0;
}
// (an age under 18: "17 year old", "aged 16", "sixteen years old", "age of 15")
static int is_young(const char *t) {
  static const char *const N[] = {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", NULL};
  int was = 0, years = 0; // (the last word: a number under 18; then "year" after it)
  int aged = 0;
  for (const char *w = t; *w; ) {
    while (*w == ' ') w++;
    const size_t n = strcspn(w, " ");
    if (!n) break;
    char o[24];
    snprintf(o, sizeof o, "%.*s", (int)(n < 23 ? n : 23), w);
    int v = 0;
    if (lv_name_num(o, strlen(o))) v = atoi(o);
    else for (int k = 0; N[k]; k++) if (!strcmp(o, N[k])) v = k + 1;
    const int young = v > 0 && v < 18, year = !strcmp(o, "year") || !strcmp(o, "years"), old = !strcmp(o, "old") || !strcmp(o, "olds");
    if ((aged && young && v > 4) || (years && old) || (was && (!strcmp(o, "yo") || !strcmp(o, "yr")))) return 1;
    years = was && year;
    aged = !strcmp(o, "aged") || (aged == 2 && !strcmp(o, "of")) ? 1 : !strcmp(o, "age") ? 2 : 0;
    was = young;
    w += n;
  }
  return 0;
}
static void words_of(const char *s, char *t, size_t cap) { t[0] = ' '; lv_name_plain(s, t + 1, cap - 2); strcat(t, " "); } // (a space at both ends)
// ("Young Boss": the one word that's never shown in a name, before one that only grown-ups are. It's taken out of t)
static void young_grown(char *t) {
  static const char *const W[] = {"boss", "wife", "wives", "widow", "mother", "mothers", "mom", "stepmom", "stepmother", "landlady", "ceo", "aunt", "madam", "housewife", "couple", NULL};
  for (char *p = t; (p = strstr(p, " young ")); ) {
    char o[24];
    const size_t l = strcspn(p + 7, " ");
    snprintf(o, sizeof o, "%.*s", (int)(l < 23 ? l : 23), p + 7);
    if (is_one(o, W)) memmove(p + 1, p + 7, strlen(p + 7) + 1); else p += 6;
  }
}
// (what's been said of a comic so far)
typedef struct { int never, doubt, grown; } Said;
static void hear(Said *o, const char *s, int story) {
  char t[4200];
  if (!s[0]) return;
  words_of(s, t, sizeof t);
  young_grown(t);
  if (story ? lv_never_story(t) : lv_never_name(t)) o->never = 1;
  if (lv_name_has(t + 1, NO) || holds(t, NO_IN) || is_young(t)) o->never = 1;
  if (lv_name_has(t + 1, DOUBT)) o->doubt = 1;
  if (lv_name_has(t + 1, GROWN)) o->grown = 1;
}
static void hear_tag(Said *o, const char *s) {
  if (lv_never_name(s) || lv_manga_never(s) || !strcmp(s, "Coming of Age") || !strcmp(s, "Age Regression")) o->never = 1;
  if (!strcmp(s, "Flat Chest") || !strcmp(s, "Teacher") || !strcmp(s, "Tomboy") || !strcmp(s, "Age Gap")) o->doubt = 1;
  if (is_one(s, GROWN_TAG)) o->grown = 1;
}
static int not_shown(const Said *o) { return o->never || (o->doubt && !o->grown); }

// ---------- the question ----------
const struct LvCSect LV_CSECT[LV_CSECTS] = {
  {"Webtoons", NULL, NULL, "KR"}, {"Manga", NULL, NULL, "JP"}, {"Romance", "Romance", NULL, NULL}, {"Harem", NULL, "Female Harem", NULL}, {"MILF", NULL, "MILF", NULL},
  {"Fantasy", "Fantasy", NULL, NULL}, {"Netorare", NULL, "Netorare", NULL}, {"Office", NULL, "Office", NULL}, {"Isekai", NULL, "Isekai", NULL}, {"Femdom", NULL, "Femdom", NULL},
  {"Comedy", "Comedy", NULL, NULL}, {"Drama", "Drama", NULL, NULL}, {"Yuri", NULL, "Yuri", NULL}, {"Supernatural", "Supernatural", NULL, NULL},
};
static const char *const GENRE[] = {"Action", "Adventure", "Comedy", "Drama", "Ecchi", "Fantasy", "Horror", "Mecha", "Music", "Mystery", "Psychological", "Romance", "Sci-Fi", "Slice of Life", "Sports", "Supernatural", "Thriller", NULL}; // (its categories are tags, but for these)

size_t lv_comics_ask(char *out, size_t cap, const LvComicAsk *q, int n, int tags, int today) {
  size_t at = 0;
#define ADD(...) do { int w_ = snprintf(out + at, cap - at, __VA_ARGS__); if (w_ < 0 || (size_t)w_ >= cap - at) return 0; at += (size_t)w_; } while (0)
  if (!cap || n < 0 || n > LV_CROWS || n + tags < 1) return 0;
  // (the days New goes by: the last year and a half. A clock that was never set says nothing)
  const int set = today > 20260101, from = set ? today - 10000 - (today / 100 % 100 > 6 ? 600 : 9400) : 20250601, to = set ? today + 1 : 20991231;
  ADD("{\"query\":\"query");
  int nv = 0;
  for (int k = 0; k < n; k++) if (q[k].what == LV_CQ_FIND || q[k].what == LV_CQ_TAG) ADD("%s$w%d:String", nv++ ? "," : "(", k);
  ADD("%s{", nv ? ")" : "");
  for (int k = 0; k < n; k++) {
    const int most = q[k].most < 1 ? 1 : q[k].most > 50 ? 50 : q[k].most;
    const struct LvCSect *s = q[k].what >= LV_CQ_SECT && q[k].what < LV_CQ_SECT + LV_CSECTS ? &LV_CSECT[q[k].what - LV_CQ_SECT] : NULL;
    const char *genre = s ? s->genre : NULL, *tag = s ? s->tag : NULL;
    const int by_tag = q[k].what == LV_CQ_TAG && !is_one(q[k].word, GENRE);
    ADD("r%d:Page(page:%d,perPage:%d){pageInfo{hasNextPage}media(type:MANGA,", k, q[k].page < 1 ? 1 : q[k].page, most);
    if (q[k].what == LV_CQ_IDS) {
      ADD("id_in:[");
      for (const char *c = q[k].word; *c; c++) if (isdigit((unsigned char)*c) || *c == ',') ADD("%c", *c);
      ADD("],genre_in:[\\\"Hentai\\\"]){...f}}");
      continue;
    }
    ADD("format_in:[MANGA,ONE_SHOT],genre_in:[\\\"Hentai\\\"");
    if (genre) ADD(",\\\"%s\\\"", genre);
    if (q[k].what == LV_CQ_TAG && !by_tag) ADD(",$w%d", k);
    ADD("],");
    if (tag) ADD("tag_in:[\\\"%s\\\"],", tag);
    if (by_tag) ADD("tag_in:[$w%d],", k);
    if (s && s->land) ADD("countryOfOrigin:%s,", s->land);
    // (its category's to say something of it, not one in ten who read it; the others may be as faint as they like)
    ADD("tag_not_in:[\\\"Loli\\\",\\\"Shota\\\",\\\"Primarily Teen Cast\\\",\\\"Primarily Child Cast\\\",\\\"School\\\",\\\"School Club\\\",\\\"Boarding School\\\",\\\"Age Regression\\\",\\\"Coming of Age\\\",\\\"Kids\\\"],minimumTagRank:%d,", tag || by_tag ? 35 : 1);
    if (q[k].what == LV_CQ_FIND) ADD("search:$w%d,sort:SEARCH_MATCH", k);
    else if (q[k].what == LV_CQ_NEW) ADD("popularity_greater:25,startDate_greater:%d,startDate_lesser:%d,sort:START_DATE_DESC", from, to);
    else if (q[k].what == LV_CQ_TREND) ADD("sort:TRENDING_DESC");
    else if (q[k].what == LV_CQ_TOP) ADD("popularity_greater:400,sort:SCORE_DESC");
    else ADD("sort:POPULARITY_DESC");
    ADD("){...f}}");
  }
  if (tags) ADD("tags:MediaTagCollection{name}genres:GenreCollection");
  ADD("}");
  if (n) ADD("fragment f on Media{id title{romaji english}synonyms countryOfOrigin status chapters averageScore popularity startDate{year}genres tags{name rank}bannerImage externalLinks{url}coverImage{extraLarge}staff(perPage:2,sort:RELEVANCE){edges{role node{name{full}}}}description(asHtml:false)}");
  ADD("\",\"variables\":{");
  nv = 0;
  for (int k = 0; k < n; k++) {
    if (q[k].what != LV_CQ_FIND && q[k].what != LV_CQ_TAG) continue;
    ADD("%s\"w%d\":\"", nv++ ? "," : "", k);
    for (const char *c = q[k].word; *c; c++) if ((unsigned char)*c >= 32 && *c != '"' && *c != '\\') ADD("%c", *c);
    ADD("\"");
  }
  ADD("}}");
#undef ADD
  return at;
}

// ---------- its answer, made small ----------
// A line each, tabs between: "T" the categories' names; "R" a row: its code, whether there's more, its comics' places in
// what follows; "C" a comic: slug, name, other names (\x1f between), genres, cover, wide picture, who made it, year,
// chapters, score, how many know it, where from, how it stands, its source, its categories' places, its story
typedef struct { char *s; size_t n, cap; int bad; } Txt;
static void add(Txt *t, const char *fmt, ...) {
  va_list a;
  for (int again = 0; again < 2 && !t->bad; again++) {
    va_start(a, fmt);
    const int w = t->cap > t->n ? vsnprintf(t->s + t->n, t->cap - t->n, fmt, a) : vsnprintf(NULL, 0, fmt, a);
    va_end(a);
    if (w < 0) { t->bad = 1; return; }
    if (t->n + (size_t)w < t->cap) { t->n += (size_t)w; return; }
    const size_t cap = (t->n + (size_t)w + 1) * 3 / 2 + 4096;
    char *s = realloc(t->s, cap);
    if (!s) { t->bad = 1; return; }
    t->s = s; t->cap = cap;
  }
}
static const char *str_or(const Json *j, int obj, const char *key, char *buf, size_t cap) { // ("" for what isn't said)
  const int k = json_get(j, obj, key);
  buf[0] = 0;
  if (k >= 0 && j->t[k].type == J_STR) json_str(j, k, buf, cap);
  return buf;
}
typedef struct { char name[64]; } TagName;
typedef struct { TagName *l; int n, cap; } TagNames;
static int tag_place(TagNames *t, const char *name) {
  if (!name[0] || strlen(name) >= sizeof t->l->name || strpbrk(name, "\t\n\r")) return -1;
  for (int k = 0; k < t->n; k++) if (!strcmp(t->l[k].name, name)) return k;
  if (t->n >= 4000) return -1;
  if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 512; TagName *l = realloc(t->l, (size_t)cap * sizeof *l); if (!l) return -1; t->l = l; t->cap = cap; }
  strcpy(t->l[t->n].name, name);
  return t->n++;
}
// Whether a page is a comic's own on a publisher's site whose pages name a wide picture (og:image), the best first; -1: it isn't
// (Lezhin's and Bomtoon's own hide it from those who aren't signed in; their editions in other countries name it, 720x330. The
//  smaller pages of those first: 25 KB, against 90 and 170)
int lv_comic_page(const char *url) {
  static const char *const P[] = {"toptoon.com/comic/ep_list/", "lezhinfr.com/detail/", "lezhinde.com/detail/", "delitoonb.de/detail/", "delitoon.de/detail/", "delitoon.com/detail/", "lezhinx.com/detail/", "lezhinth.com/detail/",
    "bomtoon.tw/detail/", "lezhin.es/detail/", "toomics.com/", "bomtoon.com/comic/ep_list/", "comic-days.com/episode/", "ynjn.jp/title/", "magazine.yanmaga.jp/c/", "ganganonline.com/title/", "ganma.jp/", "wecomics.in.th/comics/"};
  if (strncmp(url, "https://", 8)) return -1;
  url += 8;
  if (!strncmp(url, "www.", 4)) url += 4;
  for (int k = 0; k < (int)(sizeof P / sizeof *P); k++) if (!strncmp(url, P[k], strlen(P[k])) && url[strlen(P[k])]) return k;
  return -1;
}
int lv_wide_of(const char *html, char *out, size_t cap) {
  if (cap) out[0] = 0;
  const char *p = html ? strstr(html, "property=\"og:image\"") : NULL, *c = p ? strstr(p, "content=\"") : NULL;
  if (!c || c - p > 40 || strncmp(c += 9, "https://", 8)) return 0;
  const size_t n = strcspn(c, "\"' \t\r\n<>\\");
  if (c[n] != '"' || n >= cap) return 0;
  memcpy(out, c, n); out[n] = 0;
  lv_unent(out);
  // (the site's own sign, for all it doesn't show a picture of)
  static const char *const SIGN[] = {"/common/", "/logo", "logo_", "splash.", "sns-share", "sns_share", "default-share", "/main_link_img"};
  for (size_t k = 0; k < sizeof SIGN / sizeof *SIGN; k++) if (strstr(out, SIGN[k])) return out[0] = 0;
  return 1;
}
// (one comic: a line, or none if it's never to be shown. 1: it's there)
static int pack_one(const Json *j, int m, int asked, Txt *o, TagNames *names) {
  char s[512], title[200], alt[420] = "", poster[240], banner[240], by[96] = "", genres[96] = "", tags[700] = "", story[640] = "";
  Said said = {0};
  const int id = (int)json_gn(j, m, "id"), t = json_get(j, m, "title");
  if (id <= 0 || t < 0 || j->t[t].type != J_OBJ) return 0;
  char ro[256];
  str_or(j, t, "english", s, sizeof s); str_or(j, t, "romaji", ro, sizeof ro);
  if (!s[0] && !ro[0]) return 0;
  lv_text_put(title, sizeof title, s[0] ? s : ro);
  hear(&said, s, 0); hear(&said, ro, 0);
  // (its other names: a webtoon's other English ones first, a manga's own in Latin letters: as the sites have them)
  size_t na = 0;
  char land[8];
  if (!s[0] || !strcmp(s, ro)) ro[0] = 0;
  str_or(j, m, "countryOfOrigin", land, sizeof land);
  if (ro[0] && !strcmp(land, "JP")) { na += (size_t)snprintf(alt, sizeof alt, "%.200s", ro); ro[0] = 0; }
  const int syn = json_get(j, m, "synonyms");
  if (syn >= 0 && j->t[syn].type == J_ARR) for (int x = json_at(j, syn, 0); x >= 0; x = json_next(j, syn, x)) {
    char k[256];
    json_str(j, x, s, sizeof s);
    hear(&said, s, 0);
    lv_name_plain(s, k, sizeof k);
    if (strlen(k) < 4 || strlen(k) * 2 < strlen(s) || na + strlen(s) + 2 >= sizeof alt) continue; // (in other letters than Latin ones: nothing to search a site for)
    na += (size_t)snprintf(alt + na, sizeof alt - na, "%s%s", na ? "\x1f" : "", s);
  }
  if (ro[0] && na + strlen(ro) + 2 < sizeof alt) snprintf(alt + na, sizeof alt - na, "%s%s", na ? "\x1f" : "", ro);
  for (char *c = alt; *c; c++) if ((unsigned char)*c < 32 && *c != '\x1f') *c = ' ';
  int ng = 0, ntags = 0;
  size_t nt = 0;
  const int g = json_get(j, m, "genres"), tg = json_get(j, m, "tags");
  if (g >= 0 && j->t[g].type == J_ARR) for (int x = json_at(j, g, 0); x >= 0; x = json_next(j, g, x)) {
    json_str(j, x, s, sizeof s);
    if (!strcmp(s, "Hentai")) continue;
    hear_tag(&said, s);
    lv_text_genre(genres, sizeof genres, s, &ng);
    const int k = tag_place(names, s);
    if (k >= 0 && nt + 8 < sizeof tags) { nt += (size_t)snprintf(tags + nt, sizeof tags - nt, "%s%d", nt ? " " : "", k); ntags++; }
  }
  if (tg >= 0 && j->t[tg].type == J_ARR) for (int x = json_at(j, tg, 0); x >= 0; x = json_next(j, tg, x)) {
    if (j->t[x].type != J_OBJ) continue;
    str_or(j, x, "name", s, sizeof s);
    hear_tag(&said, s);
    ntags++;
    if (json_gn(j, x, "rank") >= 15) { const int k = tag_place(names, s); if (k >= 0 && nt + 8 < sizeof tags) nt += (size_t)snprintf(tags + nt, sizeof tags - nt, "%s%d", nt ? " " : "", k); }
  }
  {
    const int d = json_get(j, m, "description");
    char *big = d >= 0 && j->t[d].type == J_STR ? malloc(4096) : NULL;
    if (big) { json_str(j, d, big, 4096); lv_unent(big); hear(&said, big, 1); lv_text_story(story, sizeof story, big); free(big); }
  }
  const int people = (int)json_gn(j, m, "popularity");
  // (hardly anybody knows it and next to nothing's said of it: nobody can say what it is)
  if (!asked && ((people < 40 && ntags < 4 && strlen(story) < 60) || (people < 150 && !said.grown && strcmp(land, "KR")))) return 0;
  if (not_shown(&said)) return 0;
  const int c = json_get(j, m, "coverImage"), d = json_get(j, m, "startDate"), st = json_get(j, m, "staff");
  poster[0] = 0;
  if (c >= 0 && j->t[c].type == J_OBJ) lv_text_url(poster, sizeof poster, str_or(j, c, "extraLarge", s, sizeof s));
  lv_text_url(banner, sizeof banner, str_or(j, m, "bannerImage", s, sizeof s));
  const int ln = json_get(j, m, "externalLinks"), wide = !banner[0]; // (none: its publisher's own page has a wide one)
  char logo[140] = ""; // (and a page there that has its logo)
  int far = 99;
  if (ln >= 0 && j->t[ln].type == J_ARR) for (int x = json_at(j, ln, 0); x >= 0; x = json_next(j, ln, x)) {
    if (j->t[x].type != J_OBJ) continue;
    str_or(j, x, "url", s, sizeof s);
    if (!logo[0]) { snprintf(logo, sizeof logo, "https%.*s", (int)sizeof logo - 6, strncmp(s, "http://", 7) ? strncmp(s, "https", 5) ? "" : s + 5 : s + 4); if (strlen(s) + 2 > sizeof logo || !lv_logo_page(logo)) logo[0] = 0; }
    const int is = wide ? lv_comic_page(s) : -1;
    if (is < 0 || is >= far || strlen(s) > 200 || strpbrk(s, " \t\r\n\"#")) continue;
    far = is;
    snprintf(banner, sizeof banner, "%.200s" LV_WIDE_OF, s);
  }
  if (st >= 0 && j->t[st].type == J_OBJ) {
    const int ed = json_get(j, st, "edges");
    if (ed >= 0 && j->t[ed].type == J_ARR) for (int x = json_at(j, ed, 0); x >= 0; x = json_next(j, ed, x)) {
      if (j->t[x].type != J_OBJ) continue;
      const int nd = json_get(j, x, "node"), nm = nd >= 0 && j->t[nd].type == J_OBJ ? json_get(j, nd, "name") : -1;
      if (nm < 0 || j->t[nm].type != J_OBJ) continue;
      str_or(j, nm, "full", s, sizeof s);
      if (!s[0] || strstr(by, s) || strlen(by) + strlen(s) + 3 >= sizeof by) continue;
      if (by[0]) strcat(by, ", ");
      strcat(by, s);
    }
    for (char *q = by; *q; q++) if ((unsigned char)*q < 32) *q = ' ';
  }
  char state[24];
  str_or(j, m, "status", state, sizeof state);
  if (strlen(land) != 2 || !isupper((unsigned char)land[0]) || !isupper((unsigned char)land[1])) strcpy(land, "-");
  add(o, "C\tal/%d\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%s\t%d\t0\t%s\t%s\t%s\n", id, title, alt, genres, poster, banner, by, d >= 0 && j->t[d].type == J_OBJ ? (int)json_gn(j, d, "year") : 0,
      (int)json_gn(j, m, "chapters"), (int)json_gn(j, m, "averageScore"), people, land, !strcmp(state, "RELEASING") ? 1 : !strcmp(state, "FINISHED") ? 2 : 0, tags, story, logo);
  return 1;
}
char *lv_comics_pack(const char *json, size_t len, const LvComicAsk *q, int n, int *count) {
  Json j;
  *count = 0;
  if (json_parse(&j, json, len)) return NULL;
  const int data = j.n ? json_get(&j, 0, "data") : -1;
  Txt list = {0}, rows = {0}, out = {0};
  TagNames names = {0};
  int *ids = NULL, nids = 0, cap = 0, seen = 0;
  if (data >= 0 && j.t[data].type == J_OBJ) {
    // (all the categories first, so that they have the same places in each)
    const int gs = json_get(&j, data, "genres"), ts = json_get(&j, data, "tags");
    char s[128];
    if (gs >= 0 && j.t[gs].type == J_ARR) for (int x = json_at(&j, gs, 0); x >= 0; x = json_next(&j, gs, x)) if (strcmp(json_str(&j, x, s, sizeof s), "Hentai")) tag_place(&names, s);
    if (ts >= 0 && j.t[ts].type == J_ARR) for (int x = json_at(&j, ts, 0); x >= 0; x = json_next(&j, ts, x)) if (j.t[x].type == J_OBJ) tag_place(&names, str_or(&j, x, "name", s, sizeof s));
    seen = names.n > 0 && !n;
    for (int k = 0; k < n; k++) {
      const char a[3] = {'r', (char)('0' + k), 0}; // (LV_CROWS: one figure)
      const int page = json_get(&j, data, a), media = page >= 0 && j.t[page].type == J_OBJ ? json_get(&j, page, "media") : -1;
      if (media < 0 || j.t[media].type != J_ARR) continue;
      seen++;
      const int info = json_get(&j, page, "pageInfo"), nx = info >= 0 && j.t[info].type == J_OBJ ? json_get(&j, info, "hasNextPage") : -1;
      add(&rows, "R\t%d\t%d\t", q[k].what, nx >= 0 && j.t[nx].type == J_TRUE);
      int first = 1;
      for (int m = json_at(&j, media, 0); m >= 0; m = json_next(&j, media, m)) {
        if (j.t[m].type != J_OBJ) continue;
        const int id = (int)json_gn(&j, m, "id");
        int at = -1;
        for (int i = 0; i < nids && at < 0; i++) if (ids[i] == id) at = i;
        if (at < 0) {
          if (nids == cap) { const int c = cap ? cap * 2 : 256; int *p = realloc(ids, (size_t)c * sizeof *p); if (!p) break; ids = p; cap = c; }
          if (!pack_one(&j, m, q[k].what == LV_CQ_IDS, &list, &names)) continue;
          ids[at = nids++] = id;
        }
        add(&rows, "%s%d", first ? "" : " ", at);
        first = 0;
      }
      add(&rows, "\n");
    }
  }
  json_free(&j);
  if (seen) {
    add(&out, "T");
    for (int k = 0; k < names.n; k++) add(&out, "\t%s", names.l[k].name);
    add(&out, "\n%s%s", rows.s ? rows.s : "", list.s ? list.s : "");
  }
  const int ok = seen && !rows.bad && !list.bad && !out.bad;
  *count = nids;
  free(rows.s); free(list.s); free(ids); free(names.l);
  if (!ok) { free(out.s); return NULL; }
  return out.s;
}
int lv_comic_book_ok(const LvBook *b) {
  Said said = {0};
  if (lv_ai_hidden(b->title) || lv_ai_hidden(b->tags) || lv_never_name(b->tags) || lv_manga_never(b->tags) || lv_manga_never(b->title)) return 0;
  hear(&said, b->title, 0);
  return !not_shown(&said);
}
void lv_comic_short(const char *title, char *out, size_t cap) {
  const char *s = title, *e = s + strlen(s);
  while (*s == ' ') s++;
  while (*s == '[' || *s == '(') { // (what's in brackets before it)
    int deep = 0;
    const char *c = s;
    for (; *c; c++) { if (strchr("[(", *c)) deep++; else if (strchr("])", *c) && !--deep) break; }
    if (!*c) break;
    for (s = c + 1; *s == ' '; ) s++;
  }
  for (;;) { // (and after it)
    while (e > s && e[-1] == ' ') e--;
    if (e == s || !strchr("])}", e[-1])) break;
    int deep = 0;
    const char *c = e - 1;
    for (; c >= s; c--) { if (strchr("])}", *c)) deep++; else if (strchr("[({", *c) && !--deep) break; }
    if (c < s) break;
    e = c;
  }
  for (const char *c = s; c < e; c++) { // ("Its Name | In English")
    int letters = 0;
    if (*c != '|') continue;
    for (const char *q = c + 1; q < e && *q != '|'; q++) letters += isalpha((unsigned char)*q) != 0;
    if (letters < 3) { if (c > s) e = c; break; }
    for (s = c + 1; s < e && *s == ' '; ) s++;
    c = s - 1;
  }
  while (e > s && e[-1] == ' ') e--;
  if (e - s < 2) { s = title; e = s + strlen(s); }
  snprintf(out, cap, "%.*s", (int)(e - s), s);
}
char *lv_comics_books(int src, int code, const LvBook *b, int n, int more) {
  Txt rows = {0}, list = {0}, out = {0};
  TagNames names = {0};
  int m = 0;
  add(&rows, "R\t%d\t%d\t", code, more);
  for (int k = 0; k < n; k++) {
    char title[200], name[200], cover[400], id[200], genres[96] = "", tags[700] = "";
    lv_text_put(title, sizeof title, b[k].title); lv_comic_short(title, name, sizeof name); lv_text_put(id, sizeof id, b[k].id); lv_text_url(cover, sizeof cover, b[k].cover);
    if (!title[0] || !id[0] || !lv_comic_book_ok(&b[k])) continue;
    size_t nt = 0;
    int ng = 0;
    for (const char *p = b[k].tags; *p; ) {
      char one[64];
      const size_t l = strcspn(p, "|");
      const char *w = p, *colon = memchr(p, ':', l);
      if (colon) w = colon + 1; // ("female:…")
      const size_t wl = l - (size_t)(w - p);
      if (wl && wl < sizeof one) {
        snprintf(one, sizeof one, "%.*s", (int)wl, w);
        one[0] = (char)toupper((unsigned char)one[0]);
        if (strcasecmp(one, "english") && strcasecmp(one, "translated") && strcasecmp(one, "hentai")) {
          lv_text_genre(genres, sizeof genres, one, &ng);
          const int at = tag_place(&names, one);
          if (at >= 0 && nt + 8 < sizeof tags) nt += (size_t)snprintf(tags + nt, sizeof tags - nt, "%s%d", nt ? " " : "", at);
        }
      }
      p += l; if (*p) p++;
    }
    add(&list, "C\t%s/%s\t%s\t%s\t%s\t%s\t\t%s\t0\t%d\t0\t0\t-\t0\t%d\t%s\t\n", LV_MSRC[src].name, id, name, strcmp(name, title) ? title : "", genres, cover, b[k].token, b[k].pages, src + 1, tags);
    add(&rows, "%s%d", m ? " " : "", m);
    m++;
  }
  add(&out, "T");
  for (int k = 0; k < names.n; k++) add(&out, "\t%s", names.l[k].name);
  add(&out, "\n%s\n%s", rows.s ? rows.s : "", list.s ? list.s : "");
  const int ok = !rows.bad && !list.bad && !out.bad;
  free(rows.s); free(list.s); free(names.l);
  if (!ok) { free(out.s); return NULL; }
  return out.s;
}
// ----- what two sites show large on their front pages -----
const struct LvFrontOf LV_FRONT[LV_FRONTS] = {{MS_OMEGA, "https://omegascans.org/"}, {MS_MDISTRICT, "https://mangadistrict.com/"}};
// (what's behind a mark, up to a quote or a tag, before end)
static int behind(const char *p, const char *end, const char *mark, char *out, size_t cap) {
  const char *s = strstr(p, mark);
  out[0] = 0;
  if (!s || s >= end) return 0;
  s += strlen(mark);
  size_t n = strcspn(s, "\"<");
  if (s + n > end) return 0;
  if (n >= cap) for (n = cap - 1; n && ((unsigned char)s[n] & 0xC0) == 0x80; n--) ; // (not in the middle of a letter)
  memcpy(out, s, n); out[n] = 0;
  lv_unent(out);
  return out[0] != 0;
}
// (a list inside a text inside a page's code: {\"heroes\":[{\"id\":4,... -> [{"id":4,... NULL: it isn't there, or not all of it)
static char *list_within(const char *html, const char *mark) {
  enum { MOST = 96 << 10 };
  const char *p = strstr(html, mark);
  if (!p) return NULL;
  p += strlen(mark) - 1;
  const size_t room = strnlen(p, MOST);
  char *o = malloc(room + 1);
  int deep = 0, text = 0, esc = 0;
  size_t n = 0;
  for (size_t k = 0; o && k < room; k++) {
    char c = p[k];
    if (c == '"') break; // (the text ends before the list does)
    if (c == '\\') {
      if (++k >= room) break;
      c = p[k];
      if (c == 'u') { if (!text || esc) break; o[n++] = '\\'; } // (as it is: the list's own reader knows it)
      else if (c != '"' && c != '\\' && c != '/') c = ' ';
    }
    o[n++] = c;
    if (text) { if (esc) esc = 0; else if (c == '\\') esc = 1; else if (c == '"') text = 0; }
    else if (c == '"') text = 1;
    else if (c == '[' || c == '{') deep++;
    else if ((c == ']' || c == '}') && !--deep) { o[n] = 0; return o; }
  }
  free(o);
  return NULL;
}
static int front_ok(LvFront *f, int src) {
  LvBook b;
  f->src = src;
  memset(&b, 0, sizeof b);
  snprintf(b.title, sizeof b.title, "%s", f->title);
  return f->id[0] && f->title[0] && !strncmp(f->banner, "https://", 8) && !strncmp(f->page, "https://", 8) && !strpbrk(f->page, "\"' <>#") && lv_comic_book_ok(&b);
}
int lv_comics_front(int src, const char *html, LvFront *out, int cap) {
  int n = 0;
  if (!html) return 0;
  if (src == MS_OMEGA) { // ({"banner":"https://...png","is_hidden":false,"series":{"series_slug":"...","id":758,"title":"...","description":"..."}}; its own server makes the pictures of 3 MB smaller)
    char *l = list_within(html, "\\\"heroes\\\":[");
    Json j;
    if (!l || json_parse(&j, l, strlen(l)) != 0) { free(l); return 0; }
    for (int h = json_at(&j, 0, 0); h >= 0 && n < cap; h = json_next(&j, 0, h)) {
      LvFront *f = &out[n];
      char s[260], w[300];
      const int o = json_get(&j, h, "series"), hid = json_get(&j, h, "is_hidden");
      memset(f, 0, sizeof *f);
      if (o < 0 || j.t[o].type != J_OBJ || (hid >= 0 && j.t[hid].type == J_TRUE) || json_gn(&j, o, "id") < 1) continue;
      snprintf(f->id, sizeof f->id, "/chapter/query?page=1&perPage=500&series_id=%d", (int)json_gn(&j, o, "id"));
      json_gs(&j, o, "title", f->title, sizeof f->title);
      json_gs(&j, o, "description", f->story, sizeof f->story);
      json_gs(&j, o, "series_slug", s, sizeof s);
      snprintf(f->page, sizeof f->page, "https://omegascans.org/series/%.200s", s);
      json_gs(&j, h, "banner", w, sizeof w);
      if (!s[0] || strncmp(w, "https://media.omegascans.org/", 29) || strpbrk(w, "&?#%\"' ")) continue;
      snprintf(f->banner, sizeof f->banner, "https://omegascans.org/_next/image?url=%s&w=1080&q=75", w);
      n += front_ok(f, src);
    }
    json_free(&j);
    free(l);
    return n;
  }
  for (const char *p = strstr(html, "splide__slide reco-slide\""), *next; p && n < cap; p = next) {
    next = strstr(p + 10, "splide__slide reco-slide\"");
    const char *e = strstr(p, "</li>");
    if (!e || (next && next < e)) e = next ? next : p + strlen(p);
    LvFront *f = &out[n];
    memset(f, 0, sizeof *f);
    char small[600];
    behind(p, e, "reco-slide-title\">", f->title, sizeof f->title);
    behind(p, e, "reco-slide-description\">", f->story, sizeof f->story);
    behind(p, e, "reco-slide-cta\" href=\"", f->page, sizeof f->page);
    behind(p, e, "data-bg=\"", f->banner, sizeof f->banner);
    const size_t l = strlen(f->banner);
    if ((l < 5 || strcmp(f->banner + l - 5, ".webp")) && behind(p, e, "data-bg-md=\"", small, sizeof small)) memcpy(f->banner, small, sizeof small); // (as it was handed in, a picture of megabytes: the one made of it)
    const char *at = strstr(f->page, "/series/");
    if (at) snprintf(f->id, sizeof f->id, "%.*s", (int)sizeof f->id - 1, at);
    n += front_ok(f, src);
  }
  return n;
}
char *lv_comics_fronts(int code, const LvFront *f, int n) {
  Txt out = {0}, row = {0}, list = {0};
  int m = 0;
  add(&row, "T\nR\t%d\t0\t", code);
  for (int nth = 0, more = 1; more; nth++) { // (each site's first, then each one's second ...)
    more = 0;
    for (int s = 0; s < LV_FRONTS; s++) {
      int k = 0, seen = 0;
      while (k < n && !(f[k].src == LV_FRONT[s].src && seen++ == nth)) k++;
      if (k == n) continue;
      more = 1;
      char title[200], name[200], id[200], poster[400], banner[600], story[640];
      lv_text_put(title, sizeof title, f[k].title); lv_comic_short(title, name, sizeof name); lv_text_put(id, sizeof id, f[k].id); lv_text_url(poster, sizeof poster, f[k].poster); lv_text_url(banner, sizeof banner, f[k].banner);
      lv_text_put(story, sizeof story, f[k].story);
      if (!name[0] || !poster[0] || !banner[0]) continue;
      add(&list, "C\t%s/%s\t%s\t%s\t\t%s\t%s\t\t0\t0\t0\t0\t-\t0\t%d\t\t%s\n", LV_MSRC[f[k].src].name, id, name, strcmp(name, title) ? title : "", poster, banner, f[k].src + 1, story);
      add(&row, "%s%d", m ? " " : "", m);
      m++;
    }
  }
  add(&out, "%s\n%s", row.s ? row.s : "", list.s ? list.s : "");
  const int ok = m && !row.bad && !list.bad && !out.bad;
  free(row.s); free(list.s);
  if (!ok) { free(out.s); return NULL; }
  return out.s;
}
int lv_comics_poster(const char *pack, const char *slug, char *out, size_t cap) {
  const size_t l = strlen(slug);
  for (const char *p = pack; p && *p; p = strchr(p, '\n'), p += p != NULL) {
    if (strncmp(p, "C\t", 2) || strncmp(p + 2, slug, l) || p[2 + l] != '\t') continue;
    const char *c = p + 2 + l;
    for (int k = 0; k < 4 && c; k++) c = strpbrk(k ? c + 1 : c, "\t\n"), c = c && *c == '\t' ? c : NULL;
    const size_t n = c ? strcspn(c + 1, "\t\n") : 0;
    if (!n || n >= cap) return 0;
    memcpy(out, c + 1, n); out[n] = 0;
    return 1;
  }
  return 0;
}
char *lv_comics_names(int code, const LvComicName *v, int n) {
  Txt out = {0};
  add(&out, "T\nR\t%d\t0\t", code);
  for (int k = 0; k < n; k++) add(&out, "%s%d", k ? " " : "", k);
  add(&out, "\n");
  for (int k = 0; k < n; k++) {
    char title[200], poster[400], slug[260];
    lv_text_put(title, sizeof title, v[k].title); lv_text_put(slug, sizeof slug, v[k].slug); lv_text_url(poster, sizeof poster, v[k].poster);
    add(&out, "C\t%s\t%s\t\t\t%s\t\t\t0\t0\t0\t0\t-\t%d\t0\t\t\n", slug, title, poster, LV_NAME_ONLY);
  }
  if (out.bad) { free(out.s); return NULL; }
  return out.s;
}

// ---------- taken apart ----------
void lv_comics_free(LvComics *c) {
  free(c->pack); free(c->l); free(c->ats); lv_cat_tags_free(&c->tags);
  memset(c, 0, sizeof *c);
}
static int between(int v, int most) { return v < 0 ? 0 : v > most ? most : v; }
int lv_comics_split(char *pack, LvComics *out) {
  memset(out, 0, sizeof *out);
  if (!pack) return 0;
  out->pack = pack;
  int lines = 0; size_t gaps = 0;
  int names = 0;
  for (const char *c = pack; *c; c++) { lines += *c == '\n'; gaps += *c == ' '; }
  if (pack[0] == 'T') for (const char *c = pack; *c && *c != '\n'; c++) names += *c == '\t';
  if (names > 4000) names = 4000;
  if (gaps > 4000000) gaps = 4000000;
  gaps += (size_t)lines + 1; // (a list of places has one more than the gaps in it)
  out->l = calloc((size_t)lines + 1, sizeof *out->l);
  out->tags.name = calloc((size_t)names + 1, sizeof *out->tags.name);
  out->tags.of = malloc(gaps * sizeof *out->tags.of);
  out->ats = malloc(gaps * sizeof *out->ats);
  int *place = malloc(((size_t)lines + 1) * sizeof *place); // (the comics' places as they're written -> where they are here)
  Said *of = calloc((size_t)names + 1, sizeof *of);         // (what each category says of those in it)
  if (!out->l || !out->tags.name || !out->tags.of || !out->ats || !place || !of) { free(place); free(of); lv_comics_free(out); return 0; }
  size_t na = 0;
  int said = 0; // (comics met so far)
  for (char *p = pack, *next; p && *p; p = next) {
    if ((next = strchr(p, '\n'))) *next++ = 0;
    if (p[1] != '\t' && p[1]) continue;
    if (p[0] == 'T') {
      for (char *c = strchr(p, '\t'); c && out->tags.n < names; ) { *c++ = 0; out->tags.name[out->tags.n++] = c; c = strchr(c, '\t'); }
      for (int k = 0; k < out->tags.n; k++) { // (a name that mustn't be there: it's nobody's)
        hear_tag(&of[k], out->tags.name[k]);
        if (of[k].never || !strcmp(out->tags.name[k], "Flat Chest")) out->tags.name[k] = "";
      }
    } else if (p[0] == 'R' && out->nrow < LV_CROWS) {
      LvComicRow *r = &out->row[out->nrow];
      char *e;
      r->code = (int)strtol(p + 1, &e, 10); r->more = (int)strtol(e, &e, 10);
      if (*e != '\t') continue;
      r->at = out->ats + na;
      for (char *c = e + 1; *c && na < gaps; c = e) { const long v = strtol(c, &e, 10); if (e == c) break; if (*e == ' ') e++; if (v < 0 || v > lines) continue; out->ats[na++] = (int)v; r->n++; }
      out->nrow++;
    } else if (p[0] == 'C') {
      char *f[18]; // (the last: not in those kept before there were logos)
      int k = 0;
      if (said > lines) break;
      place[said++] = -1;
      for (char *c = p; k < 18; ) { f[k++] = c; if (!(c = strchr(c, '\t'))) break; *c++ = 0; }
      if (k < 17 || !f[1][0] || !f[2][0]) continue;
      LvCatShow *s = &out->l[out->n];
      Said o = {0};
      hear(&o, f[2], 0); hear(&o, f[16], 1);
      for (char *c = f[3]; *c; c++) if (*c == '\x1f') *c = '\n';
      hear(&o, f[3], 0);
      const int people = between(atoi(f[11]), 10000000);
      *s = (LvCatShow){.title = f[2], .slug = f[1], .genres = f[4], .poster = f[5], .alt = f[3], .banner = f[6], .by = f[7], .story = f[16], .logo = k == 18 && lv_logo_page(f[17]) ? f[17] : "", .year = (short)between(atoi(f[8]), 2200), .episodes = (short)between(atoi(f[9]), 9999),
                       .score = (short)between(atoi(f[10]), 100), .rank = (short)(30000 / (1 + people / 50)), .src = (short)between(atoi(f[14]), MS_N), .going = (char)between(atoi(f[13]), LV_NAME_ONLY)};
      if (f[12][0] != '-') { s->land[0] = f[12][0]; s->land[1] = f[12][0] ? f[12][1] : 0; }
      s->tag = out->tags.of + out->nof;
      for (char *c = f[15], *e; *c && (size_t)out->nof < gaps; c = e) {
        const long t = strtol(c, &e, 10);
        if (e == c) break;
        if (*e == ' ') e++;
        if (t < 0 || t >= out->tags.n) continue;
        o.never |= of[t].never; o.doubt |= of[t].doubt; o.grown |= of[t].grown;
        if (!out->tags.name[t][0]) continue;
        out->tags.of[out->nof++] = (short)t; s->ntags++;
      }
      if (not_shown(&o)) { out->nof -= s->ntags; memset(s, 0, sizeof *s); continue; }
      place[said - 1] = out->n++;
    }
  }
  for (int r = 0; r < out->nrow; r++) { // (the rows were before what they name)
    int m = 0;
    for (int k = 0; k < out->row[r].n; k++) { const int v = out->row[r].at[k]; if (v < said && place[v] >= 0) out->row[r].at[m++] = place[v]; }
    out->row[r].n = m;
  }
  free(place); free(of);
  if (!out->n && !out->nrow && !out->tags.n) { lv_comics_free(out); return 0; }
  return out->n ? out->n : 1;
}

// ---------- all that has come ----------
int lv_pool_find(const LvComicPool *p, const char *slug) { return p->at.cap ? smap_get(&p->at, slug) : -1; }
void lv_pool_free(LvComicPool *p) {
  for (int k = 0; k < p->nmem; k++) free(p->mem[k]);
  free(p->mem); free(p->l); free(p->tags.name);
  smap_free(&p->at); smap_free(&p->tagat);
  memset(p, 0, sizeof *p);
}
static int hold(LvComicPool *p, void *m) {
  if (p->nmem == p->memcap) { const int cap = p->memcap ? p->memcap * 2 : 32; void **v = realloc(p->mem, (size_t)cap * sizeof *v); if (!v) return -1; p->mem = v; p->memcap = cap; }
  p->mem[p->nmem++] = m;
  return 0;
}
int lv_pool_take(LvComicPool *p, LvComics *c) {
  // (room for all of it first: it's taken whole, or not at all)
  if (p->n + c->n > p->cap) { const int cap = (p->n + c->n) * 3 / 2 + 64; LvCatShow *l = realloc(p->l, (size_t)cap * sizeof *l); if (!l) return -1; p->l = l; p->cap = cap; }
  if (p->tags.n + c->tags.n > p->tagcap) { const int cap = p->tags.n + c->tags.n + 64; const char **v = realloc(p->tags.name, (size_t)cap * sizeof *v); if (!v) return -1; p->tags.name = v; p->tagcap = cap; }
  int *place = malloc(((size_t)c->n + 1) * sizeof *place), new_ = 0;
  short *tag = malloc(((size_t)c->tags.n + 1) * sizeof *tag);
  if (!place || !tag || (!p->at.cap && smap_init(&p->at, 4096, 0)) || (!p->tagat.cap && smap_init(&p->tagat, 1024, 0)) || hold(p, NULL) || hold(p, NULL)) { free(place); free(tag); return -1; }
  for (int k = 0; k < c->tags.n; k++) {
    const char *s = c->tags.name[k];
    int t = s[0] ? smap_get(&p->tagat, s) : -1;
    if (s[0] && t < 0 && p->tags.n < 32000 && !smap_put(&p->tagat, s, p->tags.n)) { t = p->tags.n; p->tags.name[p->tags.n++] = s; new_ = 1; }
    tag[k] = (short)t;
  }
  for (int k = 0; k < c->n; k++) {
    LvCatShow *s = &c->l[k];
    int at = smap_get(&p->at, s->slug);
    const int more = at >= 0 && p->l[at].going == LV_NAME_ONLY && s->going != LV_NAME_ONLY; // (only its name was known)
    if (more || (at < 0 && smap_put(&p->at, s->slug, p->n) == 0)) {
      short *o = (short *)s->tag; int n = 0;
      for (int t = 0; t < s->ntags; t++) if (tag[o[t]] >= 0) o[n++] = tag[o[t]];
      s->ntags = (short)n;
      if (more) s->slug = p->l[at].slug; else at = p->n++;
      p->l[at] = *s;
      new_ = 1;
    } else if (at >= 0 && !p->l[at].banner[0] && s->banner[0]) { p->l[at].banner = s->banner; if (!p->l[at].story[0]) p->l[at].story = s->story; if (s->logo && s->logo[0]) p->l[at].logo = s->logo; new_ = 1; } // (here already, from a site's row: now with its wide picture)
    place[k] = at;
  }
  for (int r = 0; r < c->nrow; r++) { int m = 0; for (int k = 0; k < c->row[r].n; k++) if (place[c->row[r].at[k]] >= 0) c->row[r].at[m++] = place[c->row[r].at[k]]; c->row[r].n = m; }
  if (new_) { p->mem[p->nmem - 2] = c->pack; p->mem[p->nmem - 1] = c->tags.of; }
  else { p->nmem -= 2; free(c->pack); free(c->tags.of); } // (all of it was here)
  c->pack = NULL; c->tags.of = NULL;
  free(c->l); c->l = NULL; c->n = 0;
  free(c->tags.name); c->tags.name = NULL; c->tags.n = 0;
  free(place); free(tag);
  return 0;
}

// ---------- the same comic, on a site ----------
// A site's title without what's said beside the name: "[Mature] Some Name (Official)", "Some Name Raw",
// "(C99) [Somebody] Some Name Ch. 1-20 [English]" -> "some name"
static void bare_title(const char *s, char *out, size_t cap) {
  static const char *const END[] = {"raw", "raws", "official", "uncensored", "decensored", "mature", "webtoon", "manhwa", "manhua", "manga", "comic", "english", "eng", "complete", "completed", "ongoing", "hd", "remastered", "colored", "colorized", "free", NULL};
  static const char *const PART[] = {"chapter", "chapters", "chap", "ch", "vol", "volume", "episode", "episodes", "ep", "eps", NULL};
  char t[400];
  size_t n = 0;
  int deep = 0;
  for (const char *c = s; *c && n + 1 < sizeof t; c++) {
    if (strchr("[({", *c)) { deep++; t[n++] = ' '; }
    else if (strchr("])}", *c)) deep -= deep > 0;
    else if (!deep) t[n++] = *c;
  }
  t[n] = 0;
  lv_name_plain(t, out, cap);
  if (!out[0]) lv_name_plain(s, out, cap); // (all of it was in brackets)
  // ("… chapter 3", "… ch 1 20": from there on it's another matter)
  for (char *w = out; *w; ) {
    const size_t l = strcspn(w, " ");
    char o[16];
    snprintf(o, sizeof o, "%.*s", (int)(l < 15 ? l : 15), w);
    if (w > out && w[l] == ' ' && isdigit((unsigned char)w[l + 1]) && is_one(o, PART)) { w[-1] = 0; break; }
    w += l; while (*w == ' ') w++;
  }
  for (int nums = 0;; ) { // (words of that kind at its end, or "1 20")
    char *w = strrchr(out, ' ');
    if (!w) break;
    if (is_one(w + 1, END)) { *w = 0; nums = 0; continue; }
    char *b = lv_name_num(w + 1, strlen(w + 1)) ? w : NULL;
    if (b) { *b = 0; char *a = strrchr(out, ' '); const int two = a && lv_name_num(a + 1, strlen(a + 1)); *b = ' '; if (two && !nums) { *a = 0; nums = 1; continue; } }
    break;
  }
}
static int long_enough(const char *plain) { return strlen(plain) >= 8 && strchr(plain, ' '); } // (to stand for a longer one)
// (what's before a subtitle: "Some Name: And So On" -> "Some Name". 0: it has none)
static int head_of(const char *s, char *out, size_t cap) {
  size_t n = 0;
  for (; s[n]; n++) {
    if (n && ((s[n] == ':' && s[n + 1] == ' ') || s[n] == '~' || (s[n] == '-' && s[n - 1] == ' ' && s[n + 1] == ' ') || !strncmp(s + n, "\xe2\x80\x93", 3) || !strncmp(s + n, "\xe2\x80\x94", 3))) break;
  }
  if (!s[n] || n >= cap) return 0;
  memcpy(out, s, n); out[n] = 0;
  return 1;
}
static float one_like(const char *name, const char *title, int gallery) {
  char a[256], b[256], h[256], p[256];
  bare_title(name, a, sizeof a); bare_title(title, b, sizeof b);
  if (!a[0] || !b[0]) return 0;
  float x = lv_names_near(a, b, 0);
  if (x >= LV_SHOW_SAME) return x;
  if (head_of(title, h, sizeof h)) { bare_title(h, p, sizeof p); if (long_enough(p) && lv_names_near(a, p, 0) >= 0.95f && x < 0.9f) x = 0.9f; }
  if (head_of(name, h, sizeof h)) { bare_title(h, p, sizeof p); if (long_enough(p) && lv_names_near(p, b, 0) >= 0.95f && x < 0.88f) x = 0.88f; }
  if (gallery && x < 0.86f && long_enough(a) && !strncmp(b, a, strlen(a)) && b[strlen(a)] == ' ') x = 0.86f;
  return x;
}
static int nth_name(const LvCatShow *c, int nth, char *out, size_t cap) { // (its names, the first the one it's shown with. 0: that's all)
  const char *s = nth ? c->alt : c->title;
  if (!s || !s[0]) return 0;
  for (int k = 1; k < nth; k++) { s = strchr(s, '\n'); if (!s) return 0; s++; }
  const size_t n = nth ? strcspn(s, "\n") : strlen(s);
  snprintf(out, cap, "%.*s", (int)n, s);
  return 1;
}
float lv_comic_like(const LvCatShow *c, const char *title, int gallery) {
  char name[256], part[300];
  float best = 0;
  for (int k = 0; nth_name(c, k, name, sizeof name); k++) {
    float x = one_like(name, title, gallery);
    if (gallery) for (const char *p = title; x < 1 && p; ) { // ("Its name | In English": either)
      const char *e = strchr(p, '|');
      if (!e && p == title) break;
      snprintf(part, sizeof part, "%.*s", (int)(e ? (size_t)(e - p) : strlen(p)), p);
      const float y = one_like(name, part, 1);
      if (y > x) x = y;
      p = e ? e + 1 : NULL;
    }
    if (x > best) best = x;
  }
  return best;
}
int lv_pool_known(const LvComicPool *p, const char *title) {
  char want[256], a[256], name[256];
  bare_title(title, want, sizeof want);
  if (strlen(want) < 3) return -1;
  for (int k = 0; k < p->n; k++) {
    if (p->l[k].src || p->l[k].going == LV_NAME_NEVER) continue;
    for (int i = 0; nth_name(&p->l[k], i, name, sizeof name); i++) {
      if (isalnum((unsigned char)name[0]) && tolower((unsigned char)name[0]) != want[0]) continue; // (the most of them: no need to look closer)
      bare_title(name, a, sizeof a);
      if (!strcmp(a, want)) return k;
    }
  }
  return -1;
}
// (the words to search with: the first five, one with an apostrophe as far as that goes: the sites write it in two ways.
//  run: only as many as stand together, nothing but a space between, the longest such piece)
static void search_words(const char *name, int run, char *out, size_t cap) {
  char best[128] = "", now[128] = "";
  int words = 0;
  for (const char *s = name; ; ) {
    const char *b = s;
    while (*s && *s != ' ') s++;
    char w[128], p[128];
    snprintf(w, sizeof w, "%.*s", (int)(s - b), b);
    int cut = 0; // (a mark after it, or in it: what follows doesn't stand beside it)
    for (char *c = w; *c && !cut; c++) if (*c == '\'' || !strncmp(c, "\xe2\x80\x99", 3)) { if (c[1] && c > w) { *c = 0; cut = 1; } break; }
    lv_name_plain(w, p, sizeof p);
    const size_t l = strlen(w);
    if (l && ispunct((unsigned char)w[l - 1])) cut = 1;
    if (run && l && ispunct((unsigned char)w[0])) { if (strlen(now) > strlen(best)) strcpy(best, now); now[0] = 0; words = 0; }
    if (p[0] && words < 5 && strlen(now) + strlen(p) + 2 < sizeof now) { if (now[0]) strcat(now, " "); strcat(now, p); words++; }
    if (run && cut) { if (strlen(now) > strlen(best)) strcpy(best, now); now[0] = 0; words = 0; }
    while (*s == ' ') s++;
    if (!*s) break;
  }
  if (strlen(now) > strlen(best)) strcpy(best, now);
  lv_text_put(out, cap, best);
}
int lv_comic_words(const LvCatShow *c, int nth, char *out, size_t cap) {
  char name[256], h[256], was[6][128];
  int n = 0;
  for (int k = 0; k < 3; k++) { // (its name; that, as much as stands together; its second name; ...)
    if (!nth_name(c, k, name, sizeof name)) break;
    if (head_of(name, h, sizeof h) && strlen(h) >= 8 && strchr(h, ' ')) strcpy(name, h);
    for (int run = 0; run < 2 && n < 6; run++) {
      search_words(name, run, was[n], sizeof was[n]);
      int dup = strlen(was[n]) < 3;
      for (int i = 0; i < n && !dup; i++) dup = !strcmp(was[i], was[n]);
      if (dup) continue;
      if (n++ == nth) { lv_text_put(out, cap, was[nth]); return 1; }
    }
  }
  return 0;
}
int lv_comic_raw(const char *title) { static const char *const W[] = {"raw", "raws", NULL}; char t[400]; lv_name_plain(title, t, sizeof t); return lv_name_has(t, W); }
float lv_chapter_no(const char *s) {
  static const char *const W[] = {"chapter", "chap", "ch", "episode", "ep", NULL};
  const char *first = NULL;
  for (const char *p = s; *p; ) {
    if (isdigit((unsigned char)*p)) { if (!first) first = p; while (isdigit((unsigned char)*p) || *p == '.') p++; continue; }
    if (!isalpha((unsigned char)*p)) { p++; continue; }
    char w[16]; size_t n = 0;
    for (; isalpha((unsigned char)*p); p++) if (n + 1 < sizeof w) w[n++] = (char)tolower((unsigned char)*p);
    w[n] = 0;
    if (!is_one(w, W)) continue;
    while (*p == '.' || *p == ' ' || *p == '#' || *p == '-') p++;
    if (isdigit((unsigned char)*p)) return strtof(p, NULL);
  }
  return first ? strtof(first, NULL) : -1;
}
