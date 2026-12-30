// The Episodes page's JAV part (src/core/jav.c): the codes in names, what's never to be shown, the answers it reads
// (all made up here), what's kept of them, and how they go in among the catalogue's shows.
#include "../src/core/names.h"
#include "../src/core/jav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
#define SAME(a, b) do { if (strcmp((a), (b))) { printf("FAIL line %d: \"%s\", not \"%s\"\n", __LINE__, (a), (b)); bad = 1; } } while (0)

static void codes(void) {
  static const char *const IS[][2] = {{"SSIS-100", "SSIS-100"}, {"ssis 100 a film", "SSIS-100"}, {"[site.example] SSIS-00100 uncut", "SSIS-100"}, {"ssis00100", "SSIS-100"}, {"abp-7", ""}, {"ABP-07", "ABP-007"}, {"A FILM ADN-157C [1080p]", "ADN-157"},
    {"xyz-123-C", "XYZ-123"}, {"JUL-519", "JUL-519"}, {"HD 720 MIDV-001", "MIDV-001"}, {"h264 1080p", ""}, {"mp4-1080 top 100", ""}, {"JUL 2024", ""}, {"FHD-1080", ""}, {"part-123", ""}, {"FC2-PPV-1234567", ""}, {"SSIS-1234567", ""}, {"", ""}, {"START-301", "START-301"}};
  for (size_t k = 0; k < sizeof IS / sizeof *IS; k++) { char c[LV_JAV_CODE]; const int r = lv_jav_code(IS[k][0], c); if (strcmp(c, IS[k][1]) || r != (IS[k][1][0] != 0)) { printf("FAIL: \"%s\" is \"%s\", not \"%s\"\n", IS[k][0], c, IS[k][1]); bad = 1; } }
  CHECK(lv_jav_same("a film abp 007 hd", "ABP-007")); CHECK(lv_jav_same("abp00007", "ABP-007")); CHECK(!lv_jav_same("abp 0071", "ABP-007")); CHECK(!lv_jav_same("xabp 007", "ABP-007")); CHECK(!lv_jav_same("", "ABP-007")); CHECK(!lv_jav_same("abp 007", ""));
}
static void never(void) {
  static const char *const NO[] = {"A Barely Legal Woman", "School Uniform", "In A Sailor Uniform", "The Student", "A Private Tutor", "Female Teacher", "Cherry Boy", "Adopted Daughter", "Youthful", "A Young Wife", "Teen", "19 years old", "18yo", "Aged: age 19",
                                   "Karen-senpai\xE2\x80\x99s House", "Sensei's Room", "My Little Sister", "Mother And Son", "My Friend's Sons", "Flat Chest", "Gym Clothes", "Virgin", "College Life", "Loli", "JK Walk", "Petite", "Track And Field"};
  static const char *const YES[] = {"Married Woman", "My Son's Wife", "The Sister-In-Law", "A Person From The Office", "Mature Woman", "Nurse", "35 years old", "4 Hours", "Reason And Season", "Office Lady|Drama|Big Tits", "120 minutes", "The Lesson"};
  for (size_t k = 0; k < sizeof NO / sizeof *NO; k++) if (!lv_jav_never(NO[k])) { printf("FAIL: \"%s\" would be shown\n", NO[k]); bad = 1; }
  for (size_t k = 0; k < sizeof YES / sizeof *YES; k++) if (lv_jav_never(YES[k])) { printf("FAIL: \"%s\" wouldn't be shown\n", YES[k]); bad = 1; }
}
#define VID(t, s, v) "{\"id\":\"a" #v "\",\"title\":\"" t "\",\"keywords\":\"one, two\",\"views\":" #v ",\"url\":\"https://www.eporner.com/video-a" #v "/x/\",\"length_sec\":" #s ",\"default_thumb\":{\"src\":\"https://i.example.net/" #v ".jpg\"}}"
static const char FILMS[] = "{\"count\":7,\"videos\":[" VID("SSIS-100 A Film", 7200, 50) "," VID("ssis 100 again", 6000, 25) "," VID("SSIS-101 A Piece", 600, 90) "," VID("SSIS-102 The Student", 7200, 80) "," VID("MIDV-009 Another", 7300, 70) "," VID("No code", 7300, 60) "," VID("SSIS-103 SSIS-104 Two", 9000, 40) "]}";
static const char RSS[] = "<item><title>[x] SSIS-100 A Film 720p</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/11</guid><nyaa:seeders>9</nyaa:seeders><nyaa:infoHash>0123456789abcdef0123456789abcdef01234567</nyaa:infoHash></item>"
                          "<item><title>SSIS-100 SSIS-101 Pack</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/12</guid><nyaa:seeders>99</nyaa:seeders><nyaa:infoHash>1123456789abcdef0123456789abcdef01234567</nyaa:infoHash></item>"
                          "<item><title>SSIS-1001 Not it</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/13</guid><nyaa:seeders>99</nyaa:seeders><nyaa:infoHash>2123456789abcdef0123456789abcdef01234567</nyaa:infoHash></item>"
                          "<item><title>ssis00100 student</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/14</guid><nyaa:seeders>99</nyaa:seeders><nyaa:infoHash>3123456789abcdef0123456789abcdef01234567</nyaa:infoHash></item>";
static void lists(void) {
  char u[900];
  LvJavSeen s[8];
  lv_jav_films_url("a b", 0, u, sizeof u); SAME(u, "https://www.eporner.com/api/v2/video/search/?query=a+b&per_page=100&page=1&thumbsize=big&order=most-popular&gay=0&lq=0&format=json");
  lv_jav_find_url("one & two", u, sizeof u); SAME(u, "https://www.javdatabase.com/?post_type=movies%2Cuncensored&s=one+two");
  CHECK(lv_jav_films_read(FILMS, strlen(FILMS), "SSIS", s, 8) == 2); SAME(s[0].code, "SSIS-100"); CHECK(s[0].views == 75);
  CHECK(lv_jav_films_read(FILMS, strlen(FILMS), NULL, s, 8) == 3); SAME(s[1].code, "MIDV-009");
  CHECK(lv_jav_films_read(FILMS, strlen(FILMS), NULL, s, 1) == 1); CHECK(lv_jav_films_read("<html>", 6, NULL, s, 8) == -1); CHECK(lv_jav_films_read("{\"a\":1}", 7, NULL, s, 8) == -1);
  static const char F[] = "<a href=\"https://www.javdatabase.com/movies/ssis-100/\">x</a><a href='https://www.javdatabase.com/movies/ssis-100/'>x</a><a href=\"https://www.javdatabase.com/movies/page/2/\">x</a><a href=\"https://www.javdatabase.com/movies/midv-009/\">x</a><a href=\"/movies/";
  CHECK(lv_jav_find_read(F, s, 8) == 2); SAME(s[1].code, "MIDV-009");
  // where it can be watched
  const LvSite ep = {.kind = BK_EPORN, .base = "https://www.eporner.com"}, db = {.kind = BK_DEBRID, .base = "https://sukebei.nyaa.si"}, no = {.kind = BK_XV, .base = "https://x.example"};
  CHECK(lv_jav_ask_url(&ep, "SSIS-100", u, sizeof u) && strstr(u, "query=SSIS+100&")); CHECK(lv_jav_ask_url(&db, "SSIS-100", u, sizeof u)); SAME(u, "https://sukebei.nyaa.si/?page=rss&c=2_0&f=0&q=SSIS-100&s=seeders&o=desc"); CHECK(!lv_jav_ask_url(&no, "SSIS-100", u, sizeof u));
  int n = 0;
  LvPost *p = lv_jav_ask_read(&ep, FILMS, strlen(FILMS), "SSIS-100", &n);
  CHECK(p && n == 2 && p[0].duration == 7200); lv_posts_free(p, n);
  p = lv_jav_ask_read(&db, RSS, strlen(RSS), "SSIS-100", &n);
  CHECK(p && n == 1 && strstr(p[0].page, "/view/11#0123456789abcdef0123456789abcdef01234567/0/")); lv_posts_free(p, n);
  p = lv_jav_ask_read(&ep, FILMS, strlen(FILMS), "SSIS-999", &n); CHECK(!p && !n);
  p = lv_jav_ask_read(&no, FILMS, strlen(FILMS), "SSIS-100", &n); CHECK(!p && !n);
}
// JAVGG: a film's page there, what its player's asked and says, and its lists
#define GGTAG(k, w) "<a href=\"https://javgg.net/" k "/x/\" rel=\"tag\">" w "</a>"
static const char GG[] = "<link rel=\"canonical\" href=\"https://javgg.net/jav/ssis-100-aaa7/\" /><iframe class='metaframe rptss' src='https://f4jav.xyz/e/abc'></iframe><iframe src='https://abjav.xyz/e/GGIu6QHgKNNEV' allowfullscreen></iframe>"
  "<h1 class=\"h1titlesingle\">SSIS-100 A Film &amp; More</h1><span itemprop='duration' class='runtime'>117 Min.</span><div class=\"taglist\">" GGTAG("star", "Ann One") GGTAG("genre", "Drama") GGTAG("genre", "Nurse") GGTAG("maker", "Studio One") "</div>"
  "<a href=\"https://javgg.net/genre/other/\">School</a>";
static char *with(const char *t, const char *from, const char *to);
static void javgg(void) {
  char u[900];
  int n = 0;
  LvSite gg = {0};
  for (int k = 0; k < LV_NSITES; k++) if (LV_SITES[k].kind == BK_JAVGG) gg = LV_SITES[k];
  CHECK(lv_site_shows_only(&gg) && lv_site_episodes(&gg));
  CHECK(lv_jav_ask_url(&gg, "SSIS-100", u, sizeof u)); SAME(u, "https://javgg.net/jav/ssis-100/");
  LvPost *p = lv_jav_ask_read(&gg, GG, strlen(GG), "SSIS-100", &n);
  CHECK(p && n == 1 && p->duration == 7020 && !strcmp(p->ext, "mp4"));
  if (p) { SAME(p->page, "https://javgg.net/jav/ssis-100-aaa7/#GGIu6QHgKNNEV"); SAME(p->tags, "SSIS-100 A Film & More"); }
  CHECK(p && lv_javgg_body(p->page, u, sizeof u)); SAME(u, "{\"filecode\":\"GGIu6QHgKNNEV\",\"device\":\"web\"}");
  lv_posts_free(p, n);
  // (another film; one that isn't for showing, by its name, a kind, who's in it; nothing said of its kind; a trailer; no player that can be asked; no page at all)
  static const char *const SWAP[][2] = {{"SSIS-100 A", "SSIS-1000 A"}, {"A Film", "A Barely Legal Film"}, {">Nurse<", ">School Uniform<"}, {">Ann One<", ">Loli Ann<"}, {"/genre/x/\" rel", "/label/x/\" rel"}, {"117 Min", "3 Min"},
    {"abjav.xyz/e/", "other.xyz/e/"}, {"GGIu6QHgKNNEV", "x"}, {"GGIu6QHgKNNEV", "a b"}, {"h1titlesingle", "h2"}, {"rel=\"canonical\"", "rel=\"x\""}};
  for (int k = 0; k < 11; k++) {
    char *t = with(GG, SWAP[k][0], SWAP[k][1]);
    if (k == 4) { char *t2 = with(t, SWAP[k][0], SWAP[k][1]); free(t); t = t2; } // (both of them)
    p = lv_jav_ask_read(&gg, t, strlen(t), "SSIS-100", &n);
    if (p || n) fprintf(stderr, "javgg: %d let through\n", k);
    CHECK(!p && !n);
    lv_posts_free(p, n); free(t);
  }
  CHECK(!lv_javgg_body("https://javgg.net/jav/ssis-100/", u, sizeof u)); CHECK(!lv_javgg_body("https://javgg.net/jav/x/#a\"b", u, sizeof u)); CHECK(!lv_javgg_body("https://javgg.net/jav/x/#", u, sizeof u));
  static const char SAYS[] = "{\"title\":\"x\",\"streaming_url\":\"https:\\/\\/s5.example\\/hls\\/a\\/master.m3u8?t=1&e=2\",\"subtitles\":null}";
  CHECK(lv_javgg_file(SAYS, strlen(SAYS), u, sizeof u)); SAME(u, "https://s5.example/hls/a/master.m3u8?t=1&e=2");
  CHECK(!lv_javgg_file("{\"streaming_url\":\"\"}", 20, u, sizeof u)); CHECK(!lv_javgg_file("{\"error\":1}", 11, u, sizeof u)); CHECK(!lv_javgg_file("<html>", 6, u, sizeof u)); CHECK(!lv_javgg_file(SAYS, strlen(SAYS), u, 20));
  static const char LIST[] = "<h3><a href=\"https://javgg.net/jav/ftht-378/\">FTHT-378</a></h3><h3><a href=\"https://javgg.net/jav/mida-880-reduce-mosaic/\">MIDA-880 (Reduce Mosaic)</a></h3><h3><a href=\"https://javgg.net/jav/mida-880/\">MIDA-880</a></h3>"
    "<h3><a href=\"https://javgg.net/jav/x/\">Something</a></h3><h3><a href=\"https://javgg.net/jav/lol-100/\">LOL-100 Loli</a></h3><h3><a href=\"https://javgg.net/jav/roe-227/\">ROE-227</a></h3>";
  LvJavSeen s[8];
  CHECK(lv_javgg_list_read(LIST, s, 8) == 3); SAME(s[0].code, "FTHT-378"); SAME(s[1].code, "MIDA-880"); SAME(s[2].code, "ROE-227"); CHECK(lv_javgg_list_read(LIST, s, 2) == 2); CHECK(!lv_javgg_list_read("", s, 8));
  lv_javgg_list_url(0, u, sizeof u); SAME(u, "https://javgg.net/trending/?sort=weekly"); lv_javgg_list_url(2, u, sizeof u); SAME(u, "https://javgg.net/new-post/page/1/");
  // (cut short anywhere: read or not, never past its end)
  for (size_t k = 0; k < sizeof GG; k++) { char *t = malloc(k + 1); memcpy(t, GG, k); t[k] = 0; p = lv_jav_ask_read(&gg, t, k, "SSIS-100", &n); lv_posts_free(p, n); free(t); }
}
static const char PAGE[] = "<html><img src=\"https://www.javdatabase.com/covers/thumb/ss/ssis00100ps.webp\"><p class=\"mb-1\"><b>Title: </b>SSIS-100 A Film &amp; More\t&#8217;</p>\n<p><b>DVD ID: </b>SSIS-100</p>\n<p><b>Release Date: </b>2021-06-16</p>\n<p><b>Runtime: </b>120 (HD: 120) min.</p>\n"
  "<p><b>Studio: </b><span><a href=\"https://www.javdatabase.com/studios/one/\" rel=\"tag\">Studio One</a></span></p>\n<p><b>Genre(s): </b><a href=\"https://www.javdatabase.com/genres/drama/\">Drama</a> <a href=\"https://www.javdatabase.com/genres/nurse/\">Nurse</a> <a href=\"https://www.javdatabase.com/genres/hi-def/\">Hi-Def</a></p>\n"
  "<p><b>Idol(s)/Actress(es): </b> <a href=\"https://www.javdatabase.com/idols/a/\">Ann One</a> <a href=\"https://www.javdatabase.com/idols/b/\">Bea Two</a> <a href=\"https://www.javdatabase.com/idols/c/\">Cee Three</a></p></html>";
static char *with(const char *t, const char *from, const char *to) { const char *p = strstr(t, from); char *o = malloc(strlen(t) + strlen(to) + 1); sprintf(o, "%.*s%s%s", (int)(p - t), t, to, p + strlen(from)); return o; }
static void pages(void) {
  char u[200], l[1400];
  LvJav j = {.rank = 7}, k;
  lv_jav_page_url("SSIS-100", u, sizeof u); SAME(u, "https://www.javdatabase.com/movies/ssis-100/");
  CHECK(lv_jav_page_read(PAGE, "SSIS-100", &j)); CHECK(!j.no && j.rank == 7 && j.mins == 120 && j.date == 18794);
  SAME(j.title, "A Film & More '"); SAME(j.who, "Ann One, Bea Two, Cee Three"); SAME(j.maker, "Studio One"); SAME(j.genres, "Drama|Nurse|Hi-Def"); SAME(j.cover, "ss/ssis00100");
  lv_jav_cover(j.cover, 160, u, sizeof u); SAME(u, "https://www.javdatabase.com/covers/thumb/ss/ssis00100ps.webp");
  lv_jav_cover("jav:ss/ssis00100", 320, u, sizeof u); SAME(u, "https://www.javdatabase.com/covers/full/ss/ssis00100pl.webp" LV_JAV_FRONT);
  lv_jav_cover(j.cover, 960, u, sizeof u); SAME(u, "https://www.javdatabase.com/covers/full/ss/ssis00100pl.webp");
  lv_jav_line(&j, l, sizeof l); CHECK(lv_jav_unline(l, &k)); CHECK(!memcmp(&j, &k, sizeof j));
  CHECK(!lv_jav_unline("SSIS-100\t0\t1", &k)); CHECK(!lv_jav_unline("", &k)); CHECK(!lv_jav_unline("x\t0\t1\t1\t1\ta\tb\tc\td\te", &k));
  CHECK(lv_jav_unline("SSIS-100\t0\t1\t1\t1\tA Student\tb\tc\tDrama\te", &k) && k.no); // (the words may be more than they were)
  // (another's page, no page at all; one that isn't for showing, by each thing it says of itself)
  CHECK(!lv_jav_page_read(PAGE, "SSIS-101", &k)); CHECK(!lv_jav_page_read("<html>nothing", "SSIS-100", &k));
  static const char *const SWAP[][2] = {{"A Film", "A Barely Legal Film"}, {">Nurse<", ">School Uniform<"}, {">Nurse<", ">Cherry Boy<"}, {"Genre(s)", "Else"}};
  for (int i = 0; i < 4; i++) { char *t = with(PAGE, SWAP[i][0], SWAP[i][1]); CHECK(lv_jav_page_read(t, "SSIS-100", &k) && k.no == 1); lv_jav_line(&k, l, sizeof l); CHECK(!strstr(l, "Film")); free(t); }
  char *t = with(PAGE, "/covers/thumb/ss/ssis00100ps.webp", "/covers/full/pb/pb_e_x-1.webp"); CHECK(lv_jav_page_read(t, "SSIS-100", &k)); SAME(k.cover, "=pb/pb_e_x-1");
  lv_jav_cover(k.cover, 160, u, sizeof u); SAME(u, "https://www.javdatabase.com/covers/full/pb/pb_e_x-1.webp" LV_JAV_FRONT); free(t);
  // cut short and scrambled anywhere: read or not, never past its end
  srand(5);
  for (int i = 0; i < 4000; i++) {
    size_t n = (size_t)rand() % sizeof PAGE; char *b = malloc(n + 1); memcpy(b, PAGE, n); b[n] = 0;
    for (int f = rand() % 6; f-- && n; ) b[(size_t)rand() % n] = "<>\"&/ \n-"[rand() % 8];
    lv_jav_page_read(b, "SSIS-100", &k); lv_jav_unline(b, &k); LvJavSeen s[4]; lv_jav_find_read(b, s, 4); lv_jav_never(b); free(b);
    n = (size_t)rand() % sizeof FILMS; b = malloc(n + 1); memcpy(b, FILMS, n); b[n] = 0; if (n) b[(size_t)rand() % n] = "{}[]\",:"[rand() % 7];
    lv_jav_films_read(b, n, NULL, s, 4); free(b);
  }
}
static void join(void) {
  static const char PACK[] = "#\tFantasy\tMaid\nCopper Sky\tcopper-sky\t2014\t2\tFantasy\t/1/poster.x\t3\t40\t0 1 \nRed Hat\tred-hat\t2015\t1\tMaid\t/2/poster.x\t1\t10\t1 \n";
  LvJav j[3] = {{.rank = 0}, {.rank = 1}, {.rank = 2}};
  lv_jav_page_read(PAGE, "SSIS-100", &j[0]);
  j[1] = j[0]; strcpy(j[1].code, "MIDV-009"); j[1].who[0] = 0; strcpy(j[1].genres, "Drama"); j[1].date = 0;
  j[2] = j[0]; strcpy(j[2].code, "ABP-001"); j[2].no = 1;
  for (int pass = 0; pass < 2; pass++) {
    char *p = lv_jav_join(pass ? NULL : PACK, j, 3, 18800);
    CHECK(p != NULL);
    LvCatShow *l; LvCatTags t;
    const int n = lv_cat_split(p, &l, &t), at = pass ? 0 : 2;
    CHECK(n == at + 2);
    if (n == at + 2) {
      const LvCatShow *a = &l[at], *b = &l[at + 1];
      SAME(a->title, "SSIS-100 Ann One, Bea Two"); SAME(a->slug, "jav/ssis-100"); SAME(a->genres, "Drama, Nurse"); SAME(a->poster, "jav:ss/ssis00100"); SAME(a->banner, "jav:ss/ssis00100");
      SAME(a->story, "A Film & More ' \xC2\xB7 Studio One \xC2\xB7 120 min"); CHECK(a->year == 2021 && a->episodes == 1 && a->rank == 0 && a->days == 6 && a->ntags == 4);
      SAME(b->title, "MIDV-009 A Film & More '"); CHECK(b->year == 0 && b->ntags == 2);
      for (int k = 0; k < 4 && k < a->ntags; k++) { static const char *const T[] = {"JAV", "JAV: Drama", "JAV: Nurse", "JAV: Hi-Def"}; SAME(t.name[a->tag[k]], T[k]); }
      if (!pass) { SAME(l[0].title, "Copper Sky"); SAME(t.name[l[0].tag[0]], "Fantasy"); CHECK(!l[0].banner[0] && !l[0].story[0]); }
      CHECK(lv_jav_is(a->slug) && (pass || !lv_jav_is(l[0].slug)));
      char c[LV_JAV_CODE]; lv_jav_code_of(a->slug, c); SAME(c, "SSIS-100");
    }
    free(l); lv_cat_tags_free(&t); free(p);
  }
  for (int k = 0; k < LV_JSECTS; k++) CHECK(!lv_never_name(LV_JSECT[k].tag)); // (else the row would never have anybody in it)
}
// Where a film that has just come goes, among those that keep their places
static void place(void) {
  static const LvJavSeen L[] = {{"ABP-001", 90}, {"ABP-002", 80}, {"ABP-003", 70}, {"ABP-004", 60}, {"ABP-005", 50}};
  LvJav k[4] = {{.code = "ABP-001", .next = 16}, {.code = "ABP-003", .next = 32, .no = 1}, {.code = "ABP-005", .next = 48}};
  CHECK(lv_jav_place(L, 0, k, 3) == 0); CHECK(lv_jav_place(L, 1, k, 3) == 17);
  CHECK(lv_jav_place(L, 3, k, 3) == 17); // (one that isn't shown is no neighbour)
  k[3] = (LvJav){.code = "ABP-002", .next = 17}; CHECK(lv_jav_place(L, 3, k, 4) == 18); CHECK(lv_jav_place(L, 4, k, 0) == 0);
}
// What comes with the app (decor/jav_start.tsv): each line as the app would have kept it, nobody in it who's never to be shown, not
// even the names of those, and every row of the page full
static void start(const char *path) {
  FILE *f = fopen(path, "rb");
  char l[1200], again[1200];
  int day = 0, form = 0, all = -1, n = 0, shown = 0, row[LV_JSECTS] = {0}, last = 0;
  CHECK(f && fgets(l, sizeof l, f) && sscanf(l, "%d %d %d", &day, &form, &all) == 3 && day > 20000 && form == 2 && all == 0);
  static LvJav was[1800];
  while (f && fgets(l, sizeof l, f) && n < 1800) {
    LvJav *const j = &was[n];
    l[strcspn(l, "\n")] = 0;
    if (!lv_jav_unline(l, j)) { printf("FAIL: not a line of it: %.60s\n", l); bad = 1; break; }
    lv_jav_line(j, again, sizeof again);
    if (strcmp(l, again)) { printf("FAIL: line %d would be kept another way (the filter's words are more by now? sh tools/jav-start.sh)\n", n + 2); bad = 1; }
    CHECK(j->rank == ++n * LV_JAV_STEP && j->rank > last && j->rank < LV_JAV_LATE); last = j->rank;
    for (int k = 0; k < n - 1; k++) if (!strcmp(was[k].code, j->code)) { printf("FAIL: %s twice\n", j->code); bad = 1; }
    if (j->no) { CHECK(!j->title[0] && !j->who[0] && !j->genres[0] && !j->cover[0]); continue; }
    shown++;
    CHECK(j->cover[0] && j->date > 0 && j->title[0]);
    for (int k = 0; k < LV_JSECTS; k++) { char g[200]; snprintf(g, sizeof g, "|%s|", j->genres); char w[60]; snprintf(w, sizeof w, "|%s|", LV_JSECT[k].tag + sizeof LV_JAV_ALL + 1); row[k] += strstr(g, w) != NULL; }
  }
  if (f) fclose(f);
  CHECK(shown >= 400);
  int full = 0;
  for (int k = 0; k < LV_JSECTS; k++) full += row[k] >= 14;
  CHECK(full >= LV_JSECTS - 3); // (of some kinds there are few)
}
int main(int argc, char **argv) {
  codes(); never(); lists(); pages(); javgg(); join(); place(); start(argc > 1 ? argv[1] : "decor/jav_start.tsv");
  if (!bad) printf("jav: all passed\n");
  return bad;
}
