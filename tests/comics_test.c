// The Comics page's database: what's asked, what's taken from the answer and what's never to be shown, how it's kept,
// how the pool grows, and which of a site's books is which comic. All of it made up.
#include "../src/core/comics.h"
#include "../src/core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---------- one comic, as the database writes it ----------
typedef struct { int id; const char *en, *ro, *syn, *genres, *tags, *story, *land, *status, *cover, *banner, *links, *staff; int year, chapters, score, people; } Made;
static size_t one(char *o, size_t cap, const Made *m) {
  char en[300], ro[300];
  if (m->en) snprintf(en, sizeof en, "\"%s\"", m->en); else strcpy(en, "null");
  if (m->ro) snprintf(ro, sizeof ro, "\"%s\"", m->ro); else strcpy(ro, "null");
  char ch[16], sc[16];
  if (m->chapters) snprintf(ch, sizeof ch, "%d", m->chapters); else strcpy(ch, "null");
  if (m->score) snprintf(sc, sizeof sc, "%d", m->score); else strcpy(sc, "null");
  return (size_t)snprintf(o, cap, "{\"id\":%d,\"title\":{\"romaji\":%s,\"english\":%s},\"synonyms\":[%s],\"countryOfOrigin\":\"%s\",\"status\":\"%s\",\"chapters\":%s,\"averageScore\":%s,\"popularity\":%d,\"startDate\":{\"year\":%d},"
    "\"genres\":[%s],\"tags\":[%s],\"bannerImage\":%s,\"externalLinks\":[%s],\"coverImage\":{\"extraLarge\":\"%s\"},\"staff\":{\"edges\":[%s]},\"description\":\"%s\"}", m->id, ro, en, m->syn ? m->syn : "", m->land ? m->land : "KR", m->status ? m->status : "RELEASING",
    ch, sc, m->people ? m->people : 500, m->year ? m->year : 2020, m->genres ? m->genres : "\"Hentai\"", m->tags ? m->tags : "", m->banner ? m->banner : "null", m->links ? m->links : "", m->cover ? m->cover : "https://img.example/large/a.jpg", m->staff ? m->staff : "", m->story ? m->story : "");
}
static char *answer(const Made *const *rows, const int *n, int nrow, const char *more) {
  static char o[200000];
  size_t at = (size_t)snprintf(o, sizeof o, "{\"data\":{");
  for (int r = 0; r < nrow; r++) {
    at += (size_t)snprintf(o + at, sizeof o - at, "%s\"r%d\":{\"pageInfo\":{\"hasNextPage\":%s},\"media\":[", r ? "," : "", r, r ? "false" : "true");
    for (int k = 0; k < n[r]; k++) { if (k) o[at++] = ','; at += one(o + at, sizeof o - at, &rows[r][k]); }
    at += (size_t)snprintf(o + at, sizeof o - at, "]}");
  }
  snprintf(o + at, sizeof o - at, "%s}}", more ? more : "");
  return o;
}
#define ADULT "{\"name\":\"Primarily Adult Cast\",\"rank\":90}"
static int shown(Made m) { // (1: it's in what's made of the answer; the same once it's been kept)
  const Made *rows[] = {&m}; const int n[] = {1};
  const LvComicAsk q = {LV_CQ_POP, NULL, 1, 18};
  int count;
  const char *a = answer(rows, n, 1, NULL);
  char *p = lv_comics_pack(a, strlen(a), &q, 1, &count);
  if (!p) return -1;
  LvComics c;
  lv_comics_split(p, &c);
  const int got = c.n;
  CHECK(got == count, "%s: %d made small, %d taken apart", m.en ? m.en : m.ro, count, got);
  lv_comics_free(&c);
  return got;
}
static void filter(void) {
  const Made plain = {1, "Harbour Lights", NULL, .tags = ADULT};
  CHECK(shown(plain) == 1, "an ordinary one is shown");
#define NOT(...) do { Made m = plain; __VA_ARGS__; CHECK(shown(m) == 0, "not to be shown: %s", #__VA_ARGS__); } while (0)
#define YES(...) do { Made m = plain; __VA_ARGS__; CHECK(shown(m) == 1, "to be shown: %s", #__VA_ARGS__); } while (0)
  NOT(m.tags = "{\"name\":\"Loli\",\"rank\":5}");
  NOT(m.tags = ADULT ",{\"name\":\"School\",\"rank\":3}");
  NOT(m.tags = ADULT ",{\"name\":\"Coming of Age\",\"rank\":60}");
  NOT(m.tags = "{\"name\":\"Primarily Teen Cast\",\"rank\":60}");
  NOT(m.genres = "\"Hentai\",\"Mahou Shoujo\"");
  NOT(m.en = "High School Lights");
  NOT(m.syn = "\"Lights of the Homeroom\"");
  NOT(m.ro = "Imouto no Akari");
  NOT(m.en = "Young Lights");
  NOT(m.story = "A 17-year-old finds a lamp.");
  NOT(m.story = "He, aged 16, finds a lamp.");
  NOT(m.story = "She was at the age of fifteen when the lamp went out.");
  NOT(m.story = "A sixteen years old keeper.");
  NOT(m.story = "A little girl finds a lamp.");
  NOT(m.story = "A lamp for the children.");
  NOT(m.story = "<b>Lamps<\\/b> and teen<br>agers. A teen's lamp.");
  // (it takes a word that says so; without one it's left out)
  NOT(m.tags = NULL; m.story = "A student finds a lamp by the sea, and then another one, and in the end there are six of them.");
  YES(m.tags = NULL; m.story = "A college student finds a lamp by the sea, and then another one, and in the end there are six.");
  YES(m.story = "A student finds a lamp.");
  NOT(m.tags = "{\"name\":\"Flat Chest\",\"rank\":40},{\"name\":\"Magic\",\"rank\":40},{\"name\":\"Ships\",\"rank\":40},{\"name\":\"Sea\",\"rank\":40}");
  YES(m.tags = "{\"name\":\"Flat Chest\",\"rank\":40}," ADULT);
  YES(m.en = "Young Boss of the Harbour");
  YES(m.story = "A lamp of 17 years. The 30 year old keeper is happy with it.");
  YES(m.story = "The harbour is a young town with old lamps, and nobody there is under thirty.");
  // (known to hardly anybody, and nothing said of it)
  NOT(m.people = 12; m.tags = NULL);
  NOT(m.people = 100; m.land = "JP"; m.tags = "{\"name\":\"Magic\",\"rank\":40}"; m.story = "A lamp by the sea, and then another one, and in the end there are six of them, all lit.");
  YES(m.people = 100; m.land = "JP");
  YES(m.people = 12; m.tags = NULL; m.story = "A keeper of forty finds a lamp by the sea, and then another one, and in the end he has six.");
}

// ---------- what's asked ----------
static void question(void) {
  char o[32768];
  const LvComicAsk q[] = {{LV_CQ_TREND, NULL, 1, 18}, {LV_CQ_NEW, NULL, 1, 18}, {LV_CQ_SECT + 3, NULL, 2, 50}, {LV_CQ_FIND, "a \"quoted\" \\ word\n", 1, 50}, {LV_CQ_TAG, "Harbour", 1, 99}, {LV_CQ_TAG, "Romance", 1, 50}, {LV_CQ_IDS, "12,34;){}", 1, 50}};
  const int n = sizeof q / sizeof *q;
  const size_t l = lv_comics_ask(o, sizeof o, q, n, 1, 20261226);
  CHECK(l && l == strlen(o), "it's asked");
  Json j;
  CHECK(!json_parse(&j, o, l), "the question is JSON");
  char s[20000], w[64];
  json_gs(&j, 0, "query", s, sizeof s);
  int deep = 0, low = 0, quotes = 0;
  for (const char *c = s; *c; c++) { deep += *c == '{' || *c == '(' || *c == '['; deep -= *c == '}' || *c == ')' || *c == ']'; low |= deep < 0; quotes += *c == '"'; }
  CHECK(!deep && !low && quotes % 2 == 0, "its brackets go together (%d, %d quotes)", deep, quotes);
  CHECK(strstr(s, "query($w3:String,$w4:String,$w5:String){r0:Page(page:1,perPage:18)") == s, "%.120s", s);
  CHECK(strstr(s, "startDate_greater:20250626,startDate_lesser:20261227") != NULL, "New goes by the last year and a half");
  CHECK(strstr(s, "r2:Page(page:2,perPage:50)") && strstr(s, "tag_in:[\"Female Harem\"]"), "a section's second page");
  CHECK(strstr(s, "tag_in:[$w4]") && strstr(s, "genre_in:[\"Hentai\",$w5]"), "a category that's a tag, and one that's a genre");
  CHECK(strstr(s, "id_in:[12,34]") != NULL, "only numbers are");
  CHECK(strstr(s, "tags:MediaTagCollection{name}genres:GenreCollection}fragment") != NULL, "the categories");
  const int v = json_get(&j, 0, "variables");
  CHECK(!strcmp(json_gs(&j, v, "w3", w, sizeof w), "a quoted  word"), "what's looked for: \"%s\"", w);
  json_free(&j);
  for (size_t cap = 0; cap < l; cap += 97) CHECK(!lv_comics_ask(o, cap, q, n, 1, 20261226), "no room (%zu)", cap);
  CHECK(lv_comics_ask(o, sizeof o, q + 1, 1, 0, 20150101) && strstr(o, "startDate_greater:20250601,startDate_lesser:20991231"), "a clock that was never set");
  CHECK(lv_comics_ask(o, sizeof o, q + 1, 1, 0, 20270305) && strstr(o, "startDate_greater:20250905,startDate_lesser:20270306"), "early in a year: %.200s", strstr(o, "startDate"));
  CHECK(!lv_comics_ask(o, sizeof o, q, 0, 0, 0), "nothing's asked");
  CHECK(lv_comics_ask(o, sizeof o, q, 0, 1, 0) && !strstr(o, "fragment"), "the categories alone");
}

// ---------- what comes ----------
static void answers(void) {
  const Made a[] = {
    {11, "Harbour Lights", "Minato no Hikari", .syn = "\"Lights of the Harbour\",\"\\u6e2f\\u306e\\u5149\"", .genres = "\"Hentai\",\"Drama\",\"Romance\"", .tags = "{\"name\":\"Ships\",\"rank\":80},{\"name\":\"Rain\",\"rank\":5}," ADULT, .story = "Lamps &amp; <i>ships<\\/i>.\\n(Source: somebody)",
     .staff = "{\"role\":\"Story\",\"node\":{\"name\":{\"full\":\"A. Keeper\"}}},{\"role\":\"Art\",\"node\":{\"name\":{\"full\":\"B. Lamp\"}}}", .banner = "\"https://img.example/b.jpg\"", .chapters = 71, .score = 80, .people = 5000, .year = 2017, .status = "FINISHED"},
    {12, NULL, "Umi no Ie", .land = "JP", .tags = ADULT, .cover = "ftp://img.example/x.jpg"},
    {13, "School of Fish", NULL},
    {14, "Tide\\tTable", NULL, .tags = ADULT}};
  const Made b[] = {{12, NULL, "Umi no Ie", .land = "JP", .tags = ADULT}, {15, "Rope and Anchor", NULL, .tags = ADULT}};
  const Made *rows[] = {a, b}; const int n[] = {4, 2};
  const LvComicAsk q[] = {{LV_CQ_TREND, NULL, 1, 18}, {LV_CQ_SECT + 2, NULL, 1, 18}};
  const char *js = answer(rows, n, 2, ",\"tags\":[{\"name\":\"Rain\"},{\"name\":\"Loli\"},{\"name\":\"Ships\"},{\"name\":\"Flat Chest\"}],\"genres\":[\"Drama\",\"Hentai\"]");
  int count = -1;
  char *p = lv_comics_pack(js, strlen(js), q, 2, &count);
  CHECK(p && count == 4, "four of them, each once (%d)", count);
  if (!p) return;
  char *kept = strdup(p);
  LvComics c;
  CHECK(lv_comics_split(p, &c) == 4 && c.nrow == 2, "taken apart: %d, %d rows", c.n, c.nrow);
  const LvCatShow *s = &c.l[0];
  CHECK(!strcmp(s->title, "Harbour Lights") && !strcmp(s->slug, "al/11") && !strcmp(s->alt, "Lights of the Harbour\nMinato no Hikari"), "\"%s\" \"%s\" \"%s\"", s->title, s->slug, s->alt);
  CHECK(!strcmp(s->genres, "Drama \xc2\xb7 Romance") && !strcmp(s->story, "Lamps & ships.") && !strcmp(s->by, "A. Keeper, B. Lamp"), "\"%s\" \"%s\" \"%s\"", s->genres, s->story, s->by);
  CHECK(!strcmp(s->banner, "https://img.example/b.jpg") && s->year == 2017 && s->episodes == 71 && s->score == 80 && s->going == 2 && !strcmp(s->land, "KR") && !s->src, "its numbers");
  CHECK(!strcmp(c.l[1].title, "Umi no Ie") && !c.l[1].alt[0] && !c.l[1].poster[0] && !strcmp(c.l[1].land, "JP") && c.l[1].going == 1, "the second: \"%s\" \"%s\"", c.l[1].title, c.l[1].poster);
  CHECK(!strcmp(c.l[2].title, "Tide Table"), "no tab in a name: \"%s\"", c.l[2].title);
  CHECK(s->rank < c.l[1].rank, "the better known one's further up (%d, %d)", s->rank, c.l[1].rank);
  CHECK(c.row[0].code == LV_CQ_TREND && c.row[0].more == 1 && c.row[0].n == 3 && c.row[0].at[2] == 2, "the first row: %d", c.row[0].n);
  CHECK(c.row[1].code == LV_CQ_SECT + 2 && !c.row[1].more && c.row[1].n == 2 && c.row[1].at[0] == 1 && c.row[1].at[1] == 3, "the second: %d", c.row[1].n);
  int ships = 0, rain = 0;
  for (int k = 0; k < s->ntags; k++) { ships += !strcmp(c.tags.name[s->tag[k]], "Ships"); rain += !strcmp(c.tags.name[s->tag[k]], "Rain"); }
  CHECK(ships == 1 && !rain, "its categories, not one that hardly fits");
  for (int k = 0; k < c.tags.n; k++) CHECK(strcmp(c.tags.name[k], "Loli") && strcmp(c.tags.name[k], "Flat Chest"), "no such category to choose");
  // the pool
  LvComicPool pool = {0};
  CHECK(lv_pool_take(&pool, &c) == 0 && pool.n == 4 && c.row[1].at[1] == 3 && !c.l && !c.pack, "all of it taken");
  lv_comics_free(&c);
  const int before = pool.nmem;
  CHECK(lv_comics_split(kept, &c) == 4 && lv_pool_take(&pool, &c) == 0 && pool.n == 4 && pool.nmem == before && c.row[0].n == 3 && c.row[0].at[0] == 0, "the same again: nothing more is kept");
  lv_comics_free(&c);
  { // one more page, in another order; its own list of categories
    const Made d[] = {{16, "Net and Line", NULL, .tags = "{\"name\":\"Rain\",\"rank\":50},{\"name\":\"Ships\",\"rank\":50}," ADULT}, {11, "Harbour Lights", NULL, .tags = ADULT}};
    const Made *r[] = {d}; const int m[] = {2};
    const LvComicAsk q2 = {LV_CQ_POP, NULL, 2, 50};
    const char *a2 = answer(r, m, 1, NULL);
    p = lv_comics_pack(a2, strlen(a2), &q2, 1, &count);
    CHECK(lv_comics_split(p, &c) == 2 && lv_pool_take(&pool, &c) == 0 && pool.n == 5 && c.row[0].at[0] == 4 && c.row[0].at[1] == 0, "a second page: %d", pool.n);
    lv_comics_free(&c);
    const LvCatShow *x = &pool.l[4], *y = &pool.l[0];
    int same = 0;
    for (int i = 0; i < x->ntags; i++) for (int k = 0; k < y->ntags; k++) same += x->tag[i] == y->tag[k];
    CHECK(x->ntags == 3 && same == 2, "its categories are the pool's (%d, %d)", x->ntags, same);
    CHECK(y->year == 2017, "the one that was there stays as it was");
  }
  CHECK(lv_pool_find(&pool, "al/16") == 4 && lv_pool_find(&pool, "al/99") == -1, "found by its number");
  CHECK(lv_pool_known(&pool, "[Mature] Net and Line (Official)") == 4 && lv_pool_known(&pool, "harbour lights Raw") == 0, "known by a site's title");
  CHECK(lv_pool_known(&pool, "Net and Lines") == -1 && lv_pool_known(&pool, "Net") == -1 && lv_pool_known(&pool, "") == -1, "and only by that very name");
  { // known by name only, then all of it
    const LvComicName v[] = {{"al/77", "Old\tFavourite", "https://img.example/f.jpg"}, {"al/11", "Harbour Lights", ""}, {"al/78", "Teen Lights", ""}};
    CHECK(lv_comics_split(lv_comics_names(7, v, 3), &c) == 2 && c.nrow == 1 && c.row[0].code == 7, "two names (%d)", c.n);
    CHECK(lv_pool_take(&pool, &c) == 0 && pool.n == 6 && pool.l[5].going == LV_NAME_ONLY && !strcmp(pool.l[5].title, "Old Favourite") && pool.l[0].year == 2017, "one's new, the other's not made less");
    lv_comics_free(&c);
    const Made d[] = {{77, "Old Favourite", NULL, .tags = ADULT, .year = 1999, .people = 3}};
    const Made *r[] = {d}; const int m[] = {1};
    const LvComicAsk q3 = {LV_CQ_IDS, "77", 1, 50};
    const char *a3 = answer(r, m, 1, NULL);
    CHECK(lv_comics_split(lv_comics_pack(a3, strlen(a3), &q3, 1, &count), &c) == 1 && lv_pool_take(&pool, &c) == 0 && pool.n == 6 && pool.l[5].year == 1999 && pool.l[5].going == 1 && !strcmp(pool.l[5].slug, "al/77"), "the rest of it, in its place");
    lv_comics_free(&c);
  }
  lv_pool_free(&pool);
  // no answer, half of one, nonsense
  { // (the page that has its logo: Manta's or Tappytoon's, with a banner of its own or not)
    static const Made w[] = {
      {.id = 311, .en = "Quiet Harbour", .banner = "\"https://img.example/b.jpg\"", .links = "{\"url\":\"https://elsewhere.example/1\"},{\"url\":\"https://manta.net/en/series/quiet-harbour?seriesId=7\"}"},
      {.id = 312, .en = "Amber Sails", .links = "{\"url\":\"https://www.tappytoon.com/en/book/amber-sails\"}"},
      {.id = 313, .en = "Copper Sky", .banner = "\"https://img.example/c.jpg\"", .links = "{\"url\":\"https://manta.net.elsewhere.example/x\"}"}};
    const Made *r[1] = {w}; const int m[1] = {3}; const LvComicAsk aw = {LV_CQ_POP, NULL, 1, 20};
    char *a = answer(r, m, 1, ""); LvComics k; int no = 0;
    CHECK(lv_comics_split(lv_comics_pack(a, strlen(a), &aw, 1, &no), &k) == 3, "%d", no);
    if (no == 3) CHECK(k.l[0].logo && !strcmp(k.l[0].logo, "https://manta.net/en/series/quiet-harbour?seriesId=7") && !strcmp(k.l[0].banner, "https://img.example/b.jpg") && k.l[1].logo && !strcmp(k.l[1].logo, "https://www.tappytoon.com/en/book/amber-sails") && !(k.l[2].logo && k.l[2].logo[0]),
                       "\"%s\" \"%s\" \"%s\"", k.l[0].logo ? k.l[0].logo : "", k.l[1].logo ? k.l[1].logo : "", k.l[2].logo ? k.l[2].logo : "");
    lv_comics_free(&k);
  }
  { // (without a banner of its own: its publisher's page that names a wide picture)
    static const Made w[] = {
      {.id = 301, .en = "Quiet Harbour", .links = "{\"url\":\"https://daycomics.com/content/1\"},{\"url\":\"https://toomics.com/en/webtoon/episode/toon/8695\"},{\"url\":\"https://toptoon.com/comic/ep_list/quiet_harbour\"}"},
      {.id = 302, .en = "Amber Sails", .banner = "\"https://img.example/b.jpg\"", .links = "{\"url\":\"https://toptoon.com/comic/ep_list/amber\"}"},
      {.id = 303, .en = "Copper Sky", .links = "{\"url\":\"https://elsewhere.example/toptoon.com/comic/ep_list/x\"},{\"url\":\"http://toptoon.com/comic/ep_list/x\"},{\"url\":\"https://toptoon.com/comic/ep_list/\"},{\"url\":null},7"},
      {.id = 304, .en = "Fern Valley", .links = "{\"url\":\"https://www.toomics.com/en/webtoon/episode/toon/1\"},{\"url\":\"https://toptoon.com/comic/ep_list/a#b\"}"}};
    const Made *r[1] = {w}; const int m[1] = {4}; const LvComicAsk aw = {LV_CQ_POP, NULL, 1, 20};
    char *a = answer(r, m, 1, ""); LvComics k; int no = 0;
    CHECK(lv_comics_split(lv_comics_pack(a, strlen(a), &aw, 1, &no), &k) == 4, "%d", no);
    if (no == 4) CHECK(!strcmp(k.l[0].banner, "https://toptoon.com/comic/ep_list/quiet_harbour#wide") && !strcmp(k.l[1].banner, "https://img.example/b.jpg") && !k.l[2].banner[0] && !strcmp(k.l[3].banner, "https://www.toomics.com/en/webtoon/episode/toon/1#wide"),
                       "\"%s\" \"%s\" \"%s\" \"%s\"", k.l[0].banner, k.l[1].banner, k.l[2].banner, k.l[3].banner);
    lv_comics_free(&k);
    char u[64];
    CHECK(lv_wide_of("<meta name=\"a\"><meta property=\"og:image\" content=\"https://img.example/w.jpg?a=1&amp;b=2\" /><meta property=\"og:image:width\" content=\"750\">", u, sizeof u) && !strcmp(u, "https://img.example/w.jpg?a=1&b=2"), "%s", u);
    // (a site's own sign isn't a comic's picture; and whose pages have one, the smaller pages first)
    CHECK(!lv_wide_of("<meta property=\"og:image\" content=\"https://image.example/BOM/images/common/meta-image.jpg\">", u, sizeof u) && !lv_wide_of("<meta property=\"og:image\" content=\"https://cdn.example/img/jaymee-sns-share.jpg\">", u, sizeof u) && !u[0], "%s", u);
    CHECK(lv_comic_page("https://www.lezhinfr.com/detail/bt_1") > 0 && lv_comic_page("https://www.lezhinfr.com/detail/bt_1") < lv_comic_page("https://www.bomtoon.tw/detail/murmur") && lv_comic_page("https://toptoon.com/comic/ep_list/x") == 0 &&
          lv_comic_page("https://www.lezhinus.com/en/comic/murmur") < 0 && lv_comic_page("https://www.bomtoon.com/detail/murmur") < 0 && lv_comic_page("https://www.lezhin.es/detail/") < 0, "whose pages");
    CHECK(!lv_wide_of("<meta property=\"og:image\" content=\"/w.jpg\">", u, sizeof u) && !lv_wide_of("<meta property=\"og:image\" content=\"https://img.example/w.jpg", u, sizeof u) && !lv_wide_of("", u, sizeof u) && !lv_wide_of(NULL, u, sizeof u) && !lv_wide_of("<meta property=\"og:image\" content=\"https://img.example/w.jpg\">", u, 12) && !u[0], "%s", u);
  }
  CHECK(!lv_comics_pack("{\"errors\":[{\"message\":\"no\"}],\"data\":null}", 44, q, 2, &count), "an error");
  CHECK(!lv_comics_pack("<html>", 6, q, 2, &count), "a page");
  js = answer(rows, n, 2, NULL);
  const size_t len = strlen(js);
  for (size_t cut = 0; cut < len; cut += 61) { char *h = malloc(cut + 1); memcpy(h, js, cut); h[cut] = 0; char *x = lv_comics_pack(h, cut, q, 2, &count); if (x) { LvComics y; lv_comics_split(x, &y); lv_comics_free(&y); } free(h); }
  // (what's kept on the card, cut short or changed)
  p = lv_comics_pack(js, len, q, 2, &count);
  const size_t pl = strlen(p);
  unsigned r = 7;
  for (int k = 0; k < 4000; k++) {
    char *h = strdup(p);
    for (int i = 0; i < 1 + k % 5; i++) { r = r * 1103515245u + 12345; const size_t at = (r >> 8) % pl; h[at] = k % 7 == 0 ? 0 : "\t\n 9-TRC\x1f\xffz"[(r >> 4) % 12]; }
    LvComics y;
    LvComicPool pl2 = {0};
    if (lv_comics_split(h, &y)) {
      for (int i = 0; i < y.nrow; i++) for (int e = 0; e < y.row[i].n; e++) CHECK(y.row[i].at[e] >= 0 && y.row[i].at[e] < y.n, "a place in the list");
      for (int i = 0; i < y.n; i++) for (int e = 0; e < y.l[i].ntags; e++) CHECK(y.l[i].tag[e] >= 0 && y.l[i].tag[e] < y.tags.n, "a category");
      if (!lv_pool_take(&pl2, &y)) for (int i = 0; i < pl2.n; i++) for (int e = 0; e < pl2.l[i].ntags; e++) CHECK(pl2.l[i].tag[e] >= 0 && pl2.l[i].tag[e] < pl2.tags.n, "a category of the pool's");
    }
    lv_comics_free(&y);
    lv_pool_free(&pl2);
  }
  free(p);
}

// ---------- what two sites show large ----------
static void fronts(void) {
  static const char OMEGA[] = "<script>push([1,\"x:[{\\\"heroes\\\":[{\\\"id\\\":4,\\\"banner\\\":\\\"https://media.omegascans.org/file/a/one.webp\\\",\\\"is_hidden\\\":false,\\\"series\\\":{\\\"series_slug\\\":\\\"harbour-lights\\\",\\\"id\\\":758,\\\"title\\\":\\\"Harbour Lights\\\","
    "\\\"description\\\":\\\"A \\\\\\\"lamp\\\\\\\" [and] a boat, \\\\u2019tis all\\\\nof it \\u0026 more\\\"}},"
    "{\\\"id\\\":5,\\\"banner\\\":\\\"https://media.omegascans.org/file/a/two.png\\\",\\\"is_hidden\\\":true,\\\"series\\\":{\\\"series_slug\\\":\\\"hidden\\\",\\\"id\\\":1,\\\"title\\\":\\\"Hidden\\\"}},"
    "{\\\"id\\\":6,\\\"banner\\\":\\\"https://elsewhere.example/x.png\\\",\\\"series\\\":{\\\"series_slug\\\":\\\"other\\\",\\\"id\\\":2,\\\"title\\\":\\\"Other\\\"}},"
    "{\\\"id\\\":7,\\\"banner\\\":\\\"https://media.omegascans.org/file/a/three.png\\\",\\\"series\\\":{\\\"series_slug\\\":\\\"school-lamps\\\",\\\"id\\\":3,\\\"title\\\":\\\"School Lamps\\\"}},"
    "{\\\"id\\\":8,\\\"banner\\\":\\\"https://media.omegascans.org/file/a/four.png\\\",\\\"is_hidden\\\":false,\\\"series\\\":{\\\"series_slug\\\":\\\"amber-sails\\\",\\\"id\\\":9,\\\"title\\\":\\\"Amber Sails\\\",\\\"description\\\":null}}],\\\"next\\\":[1]\"])</script>";
#define SLIDE(id, bg, md, title, story, page) "<li class=\"splide__slide reco-slide\" data-manga-id=\"" id "\"><div class=\"reco-slide-bg\" data-bg=\"" bg "\" data-bg-md=\"" md "\"></div><h3 class=\"reco-slide-title\">" title "</h3><p class=\"reco-slide-description\">" story "</p><a class=\"reco-slide-cta\" href=\"" page "\"> Read</a></li>\n"
  static const char DISTRICT[] = "<style>.splide__slide{}</style><ul>"
    SLIDE("1", "https://cdn.mangadistrict.com/banner/copper-sky.webp", "https://mangadistrict.com/m/copper-md.webp", "Copper &amp; Sky (Official)", "Two people&#039;s boat\tand all", "https://mangadistrict.com/series/copper-sky/")
    SLIDE("2", "https://mangadistrict.com/m/fern.png", "https://mangadistrict.com/m/fern-md.webp", "Fern Valley", "", "https://mangadistrict.com/series/fern-valley/")
    SLIDE("3", "https://cdn.mangadistrict.com/banner/x.webp", "", "My Classmate", "", "https://mangadistrict.com/series/my-classmate/")
    SLIDE("4", "", "", "No Picture", "", "https://mangadistrict.com/series/no-picture/")
    SLIDE("5", "https://cdn.mangadistrict.com/banner/y.webp", "", "Quiet Sea", "The youngest in her middle school", "https://mangadistrict.com/series/quiet-sea/") "</ul>";
  LvFront *f = calloc(20, sizeof *f);
  int n = lv_comics_front(MS_OMEGA, OMEGA, f, 10);
  CHECK(n == 2, "Omega Scans: %d", n);
  CHECK(!strcmp(f[0].id, "/chapter/query?page=1&perPage=500&series_id=758") && !strcmp(f[0].title, "Harbour Lights") && !strcmp(f[0].page, "https://omegascans.org/series/harbour-lights") && !strcmp(f[1].title, "Amber Sails"), "\"%s\" \"%s\"", f[0].id, f[0].page);
  CHECK(!strcmp(f[0].banner, "https://omegascans.org/_next/image?url=https://media.omegascans.org/file/a/one.webp&w=1080&q=75"), "%s", f[0].banner);
  CHECK(!strcmp(f[0].story, "A \"lamp\" [and] a boat, ’tis all\nof it & more") && !f[1].story[0], "\"%s\"", f[0].story);
  const int d = lv_comics_front(MS_MDISTRICT, DISTRICT, f + n, 10);
  CHECK(d == 3, "MangaDistrict: %d", d); // (the story's word is met as the row's taken apart)
  CHECK(!strcmp(f[2].id, "/series/copper-sky/") && !strcmp(f[2].title, "Copper & Sky (Official)") && !strcmp(f[2].banner, "https://cdn.mangadistrict.com/banner/copper-sky.webp") && !strcmp(f[3].banner, "https://mangadistrict.com/m/fern-md.webp"), "\"%s\" \"%s\" \"%s\"", f[2].id, f[2].title, f[3].banner);
  CHECK(!lv_comics_fronts(66, f, n + d), "none has its cover yet");
  for (int k = 0; k < n + d; k++) if (k != 1) snprintf(f[k].poster, sizeof f[k].poster, "https://img.example/%d.jpg", k);
  char *p = lv_comics_fronts(66, f, n + d), u[400];
  CHECK(p && lv_comics_poster(p, "MangaDistrict//series/fern-valley/", u, sizeof u) && !strcmp(u, "https://img.example/3.jpg"), "\"%s\"", p ? u : "");
  CHECK(p && !lv_comics_poster(p, "MangaDistrict//series/fern", u, sizeof u) && !lv_comics_poster(p, "x", u, sizeof u) && !lv_comics_poster("C\tx\n", "x", u, sizeof u) && !lv_comics_poster("C\tx\tb\tc\td\t", "x", u, sizeof u) && !lv_comics_poster("", "", u, sizeof u), "no other's");
  LvComics c; LvComicPool pool = {0};
  static LvBook b[1];
  strcpy(b[0].id, "/series/copper-sky/"); strcpy(b[0].title, "Copper Sky"); strcpy(b[0].cover, "https://img.example/list.jpg");
  CHECK(lv_comics_split(lv_comics_books(MS_MDISTRICT, 1, b, 1, 0), &c) == 1 && lv_pool_take(&pool, &c) == 0 && !pool.l[0].banner[0], "one's here already, from its site's row");
  lv_comics_free(&c);
  CHECK(lv_comics_split(p, &c) == 3 && c.nrow == 1 && c.row[0].code == 66 && c.row[0].n == 3 && !strcmp(c.l[1].title, "Copper & Sky"), "%d", c.n);
  CHECK(lv_pool_take(&pool, &c) == 0 && pool.n == 3 && c.row[0].at[0] == 1 && c.row[0].at[1] == 0 && c.row[0].at[2] == 2, "one of each site's in turn (%d)", pool.n);
  CHECK(!strcmp(pool.l[0].banner, "https://cdn.mangadistrict.com/banner/copper-sky.webp") && !strcmp(pool.l[0].poster, "https://img.example/list.jpg") && !strcmp(pool.l[0].story, "Two people's boat and all") && pool.l[0].src == MS_MDISTRICT + 1, "it has its wide picture now, and its story \"%s\"", pool.l[0].story);
  lv_comics_free(&c);
  lv_pool_free(&pool);
  // cut short anywhere, or changed
  unsigned r = 11;
  for (int k = 0; k < 6000; k++) {
    char *h = strdup(k % 2 ? OMEGA : DISTRICT);
    const size_t l = strlen(h);
    r = r * 1103515245u + 12345;
    if (k % 3) h[(r >> 8) % l] = 0;
    for (int i = 0; i < k % 7; i++) { r = r * 1103515245u + 12345; h[(r >> 8) % l] = "\\\"[]{}<u,:0"[(r >> 4) % 11]; }
    const int m = lv_comics_front(k % 2 ? MS_OMEGA : MS_MDISTRICT, h, f, 3);
    CHECK(m >= 0 && m <= 3, "%d", m);
    for (int i = 0; i < m; i++) strcpy(f[i].poster, "https://img.example/p.jpg");
    if (lv_comics_split(lv_comics_fronts(66, f, m), &c)) lv_comics_free(&c);
    free(h);
  }
  free(f);
}

// ---------- a site's books ----------
static void books(void) {
  static LvBook b[6];
  strcpy(b[0].id, "/g/5"); strcpy(b[0].title, "[Lamp Works (B. Lamp)] Minato no Hikari | Harbour Lights [English]"); strcpy(b[0].tags, "female:sea|male:keeper|language:english"); strcpy(b[0].cover, "https://t.example/5.jpg"); b[0].pages = 24; strcpy(b[0].token, "ab12");
  strcpy(b[1].id, "/g/6"); strcpy(b[1].title, "Lamps"); strcpy(b[1].tags, "female:lolicon");
  strcpy(b[2].id, "/g/7"); strcpy(b[2].title, "School Lamps");
  strcpy(b[3].id, "/g/8"); strcpy(b[3].title, "Lamps, AI generated");
  strcpy(b[4].id, "/g/9"); strcpy(b[4].title, "Six Lamps"); strcpy(b[4].tags, "Ships|Sea"); b[4].pages = 200;
  strcpy(b[5].id, "/g/10"); strcpy(b[5].title, "Student Lamps"); // (nothing says of what age)
  LvComics c;
  // (what's AI-made is there until it's switched off; the never-shown ones, b[1], b[2] and so on, never are)
  CHECK(lv_comics_split(lv_comics_books(MS_HENTAIZAP, LV_CROW_SRC + MS_HENTAIZAP, b, 6, 1), &c) == 3, "three of six (%d)", c.n);
  for (int k = 0; k < c.n; k++) CHECK(strstr(c.l[k].slug, "/g/5") || strstr(c.l[k].slug, "/g/8") || strstr(c.l[k].slug, "/g/9"), "\"%s\" is never shown", c.l[k].slug);
  lv_comics_free(&c);
  lv_hide_ai(1);
  CHECK(lv_comics_split(lv_comics_books(MS_HENTAIZAP, LV_CROW_SRC + MS_HENTAIZAP, b, 6, 1), &c) == 2, "two of six (%d)", c.n);
  CHECK(c.nrow == 1 && c.row[0].code == LV_CROW_SRC && c.row[0].n == 2 && c.row[0].more, "a row of its own");
  char slug[64]; snprintf(slug, sizeof slug, "%s//g/5", LV_MSRC[MS_HENTAIZAP].name);
  CHECK(!strcmp(c.l[0].slug, slug) && c.l[0].src == MS_HENTAIZAP + 1 && c.l[0].episodes == 24 && !strcmp(c.l[0].by, "ab12") && !strcmp(c.l[0].poster, "https://t.example/5.jpg"), "\"%s\"", c.l[0].slug);
  CHECK(!strcmp(c.l[0].genres, "Sea \xc2\xb7 Keeper") && c.l[1].ntags == 2 && c.l[0].ntags == 2 && c.l[0].tag[0] == c.l[1].tag[1], "\"%s\"", c.l[0].genres);
  lv_comics_free(&c);
  lv_hide_ai(0);
}

static void shorter(const char *title, const char *want) {
  char o[200];
  lv_comic_short(title, o, sizeof o);
  CHECK(!strcmp(o, want), "%s: \"%s\"", title, o);
}
static void tiles(void) {
  shorter("Harbour Lights", "Harbour Lights");
  shorter("[Lamp Works (B. Lamp)] Minato no Hikari | Harbour Lights [English] [Digital]", "Harbour Lights");
  shorter("(C99) [Lamp Works] Harbour Lights Ch. 1-3 (Original) [English]", "Harbour Lights Ch. 1-3");
  shorter("Harbour Lights (Official)", "Harbour Lights");
  shorter("[Lamp Works] Minato no Hikari | \xe6\xb8\xaf [English]", "Minato no Hikari");
  shorter("A | Harbour Lights | Lamps", "Lamps");
  shorter("[English]", "[English]"); shorter("[[", "[["); shorter("]]", "]]"); shorter("|", "|"); shorter("", ""); shorter("  ", "  "); shorter("(a) b (c", "b (c"); shorter("a |", "a |");
}

// ---------- the same comic ----------
static void same(const char *title, const char *alt, const char *site, int gallery, int want) {
  const LvCatShow c = {.title = title, .alt = alt};
  const float x = lv_comic_like(&c, site, gallery);
  CHECK((x >= LV_SHOW_SAME) == want, "%s / %s: %.2f", title, site, x);
}
static void words(const char *title, const char *alt, int nth, const char *want) {
  const LvCatShow c = {.title = title, .alt = alt};
  char o[128] = "";
  const int r = lv_comic_words(&c, nth, o, sizeof o);
  CHECK(r == (want != NULL) && (!want || !strcmp(o, want)), "%s, %d: \"%s\"", title, nth, r ? o : "(none)");
}
static void names(void) {
  same("Harbour Lights", "", "Harbour Lights", 0, 1);
  same("Harbour Lights", "", "[Mature] Harbour Lights (Official)", 0, 1);
  same("Harbour Lights", "", "Harbour Lights Raw", 0, 1);
  same("Harbour Lights", "", "HARBOUR LIGHT\xe2\x80\x99S (Uncensored)", 0, 1);
  same("Harbour Lights", "Minato no Hikari\nLamps by the Sea", "Lamps by the Sea", 0, 1);
  same("Harbour Lights", "Minato no Hikari", "Harbour Lights 2", 0, 0);
  same("Harbour Lights", "", "Harbour Nights and Other Tales", 0, 0);
  same("Harbour Lights", "", "Harbour Lights Keeper", 0, 0);
  same("Harbour Lights", "", "Harbour Lights: The Keeper", 0, 1);
  same("Harbour Lights: The Keeper", "", "Harbour Lights", 0, 1);
  same("Lamp", "", "Lamp: The Keeper", 0, 0); // (one short word says too little)
  same("Lamp", "", "Lamp", 0, 1);
  same("Harbour Lights", "Minato no Hikari", "[Lamp Works (B. Lamp)] Minato no Hikari | Harbour Lights [English]", 1, 1);
  same("Harbour Lights", "", "Harbour Lights Ch. 1-20 [English] [Somebody]", 1, 1);
  same("Harbour Lights", "", "Harbour Lights 1-20", 1, 1);
  same("Harbour Lights", "", "Harbour Lights Rain and Wind", 1, 1);
  same("Harbour Lights", "", "Rain over Harbour Lights", 1, 0);
  same("Lamp", "", "Lamp Rain and Wind", 1, 0);
  same("Harbour Lights", "", "", 0, 0);
  same("", "", "Harbour Lights", 0, 0);
  same("Harbour Lights", "", "((((", 1, 0);
  words("Harbour Lights", "Minato no Hikari", 0, "harbour lights");
  words("Harbour Lights", "Minato no Hikari", 1, "minato no hikari");
  words("Harbour Lights", "Minato no Hikari", 2, NULL);
  words("My Keeper's Lamp by the Sea at Night", "", 0, "my keeper lamp by the");
  words("My Keeper's Lamp by the Sea at Night", "", 1, "lamp by the sea at");
  words("My Keeper\xe2\x80\x99s Lamp", "", 0, "my keeper lamp");
  words("My Keeper's Lamp", "", 1, "my keeper");
  words("Wait! Lamps Ahead", "", 1, "lamps ahead");
  words("Harbour Lights: The Keeper", "", 0, "harbour lights");
  words("\xe6\xb8\xaf", "", 0, NULL);
  CHECK(lv_comic_raw("Harbour Lights Raw") && lv_comic_raw("Harbour Lights [RAW]") && !lv_comic_raw("Harbour Drawings"), "raw");
  static const struct { const char *s; float no; } CH[] = {{"Chapter 12", 12}, {"Ch.12.5: Lamps", 12.5f}, {"Harbour Lights 2 Chapter 7", 7}, {"Vol. 2 Chapter 9", 9}, {"#4", 4}, {"Episode 3 - 10 Lamps", 3}, {"Prologue", -1}, {"", -1}, {"12", 12}, {"chapter-08", 8}};
  for (size_t k = 0; k < sizeof CH / sizeof *CH; k++) CHECK(lv_chapter_no(CH[k].s) == CH[k].no, "%s: %.1f", CH[k].s, lv_chapter_no(CH[k].s));
}

int main(void) {
  question();
  filter();
  answers();
  fronts();
  books();
  tiles();
  names();
  printf(fails ? "comics: %d failed\n" : "comics: all passed\n", fails);
  return fails != 0;
}
