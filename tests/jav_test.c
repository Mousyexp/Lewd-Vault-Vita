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
int main(void) {
  codes(); never(); lists(); pages(); join();
  if (!bad) printf("jav: all passed\n");
  return bad;
}
