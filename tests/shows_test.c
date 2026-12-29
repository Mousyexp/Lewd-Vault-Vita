// The shows behind an episode site's videos: names, which of the databases' answers are taken for the same
// show, and answers that are cut short or no answer at all.
#include "../src/core/names.h"
#include "../src/core/shows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void key(const char *t, int bare, const char *want, int ep) {
  char k[128]; int e = -1;
  const int r = lv_show_key(t, bare, k, sizeof k, &e);
  CHECK(r == (want[0] != 0) && !strcmp(k, want) && e == ep, "%s: \"%s\" %d", t, k, e);
}
static void split(const char *t, const char *want, int ep) {
  char s[64]; const int e = lv_show_split(t, s, sizeof s);
  CHECK(!strcmp(s, want) && e == ep, "%s: \"%s\" %d", t, s, e);
}
static void alike(const char *a, const char *b, int same) {
  const float x = lv_show_alike(a, b), y = lv_show_alike(b, a);
  CHECK((x >= LV_SHOW_SAME) == same && x == y, "%s / %s: %.3f %.3f", a, b, x, y);
}
static const char ANI[] =
  "{\"data\":{\"a0\":{\"media\":["
  "{\"id\":11,\"title\":{\"romaji\":\"Amber Lake 2\",\"english\":null},\"synonyms\":[],\"episodes\":2,\"averageScore\":61,\"startDate\":{\"year\":2015},\"genres\":[\"Hentai\"],\"coverImage\":{\"large\":\"https://img.example/2.jpg\"},\"bannerImage\":null},"
  "{\"id\":10,\"title\":{\"romaji\":\"Amb\\u0101 Reiku THE ANIMATION\",\"english\":\"Amber\\tLake\"},\"synonyms\":[\"Lake of Amber\"],\"episodes\":4,\"averageScore\":72,\"startDate\":{\"year\":2014},\"genres\":[\"Drama\",\"Hentai\",\"Romance\",\"Fantasy\",\"Comedy\"],\"coverImage\":{\"large\":\"https://img.example/1.jpg\"},\"bannerImage\":\"https://img.example/b1.jpg\"}]},"
  "\"a1\":{\"media\":[{\"id\":12,\"title\":{\"romaji\":\"Something Else Entirely\",\"english\":null},\"synonyms\":[],\"episodes\":1,\"averageScore\":null,\"startDate\":{\"year\":null},\"genres\":[],\"coverImage\":{\"large\":\"http://img.example/plain.jpg\"},\"bannerImage\":null}]},"
  "\"a2\":{\"media\":[]}}}";
static const char MAMA[] =
  "<html><body><img src=\"https://img.example/logo.png\"><div class=\"dt-series-cards\">"
  "<article class=\"series-card dt-ad-native\"><h3 class=\"sc-title\"><a class=\"x\" href=\"https://ad.example/\">Dawn Chorus</a></h3></article>"
  "<article class=\"series-card\"><div class=\"sc-left\"><a class=\"sc-poster\" href=\"https://site.example/tvshows/dawn/\"><img src=\"https://img.example/dawn&#038;1.webp\" srcset=\"x 175w\" alt=\"Dawn\"></a>"
  "<span class=\"sc-btn\"><span class=\"icon-star2\"></span> 8.6</span><a class=\"f\" data-post-id=\"77\"></a></div><div class=\"sc-body\"><h3 class=\"sc-title\"><a href=\"https://site.example/tvshows/dawn/\">Dawn Chorus The Animation</a></h3>"
  "<div class=\"sc-alt\">Asa &#8211; no &amp; Uta</div><div class=\"sc-meta\"><a class=\"sc-tag sc-tag-studio\" href=\"x\">Studio</a></div><div class=\"sc-meta\"><span class=\"sc-tag\">2009</span><span class=\"sc-tag\">382k views</span><span class=\"sc-tag\">3 Episodes</span></div>"
  "<p class=\"sc-desc\">Birds, and a <b>choir</b>.</p><div class=\"sc-genres\"><a href=\"g\" rel=\"tag\">Drama</a><a href=\"g\" rel=\"tag\">Romance</a></div></div></article>"
  "<article class=\"series-card\"><h3 class=\"sc-title\"><a href=\"x\">Elm Street</a></h3><p class=\"sc-desc\">A <b>story</b> about birds (Toddler).</p></article>"
  "<article class=\"series-card\"><h3 class=\"sc-title\"><a href=\"x\">Fern Valley</a></h3><div class=\"sc-genres\"><a href=\"g\">Romance</a><a href=\"g\">Shota</a></div></article></div></body></html>";

static const char MAMA2[] = // (a search, and a show's page after it)
  "<article class=\"series-card\"><h3 class=\"sc-title\"><a href=\"" LV_HMAMA "/tvshows/elm/\">Elm Street</a></h3></article>"
  "<article class=\"series-card\"><h3 class=\"sc-title\"><a href=\"" LV_HMAMA "/tvshows/dawn/\">Dawn Chorus The Animation</a></h3><div class=\"sc-alt\">Asa no Uta</div></article>"
  "<a class=\"dt-se-item\" href=\"" LV_HMAMA "/episodes/dawn-chorus-episode-1/\"><img src=\"https://img.example/1.webp\"></a>"
  "<a class=\"dt-se-item\" href=\"" LV_HMAMA "/episodes/dawn-chorus-episode-2/\"><img src=\"https://img.example/2.webp\"></a>"
  "<a class=\"dt-se-item\" href=\"" LV_HMAMA "/tvshows/dawn/\"><img src=\"https://img.example/3.webp\"></a>";

static void stills(void) { // (an episode's own still: whose are worth having, and those kept)
  CHECK(lv_still_worth("Hentai Moon") == 2 && lv_still_worth("Hentaigasm") == 1 && lv_still_worth("Some new site") == 1 && lv_still_worth("MioHentai") == 0 && lv_still_worth("Debrid") == 0, "worth");
  int known = 0; // (every one of those is a source there is: a site renamed isn't forgotten here)
  for (int k = 0; k < LV_NBUILTIN; k++) known += lv_still_worth(LV_SITES[k].name) != 1;
  CHECK(known == 11, "%d of the sources known", known);
  const LvStill a[] = {{1, "https://a.test/1.jpg"}, {2, "https://a.test/2.jpg?x=1&y"}, {12, "https://a.test/12.webp"}}, b[] = {{3, "https://b.test/3.jpg"}}, bad[] = {{1, "http://a.test/1.jpg"}, {2, "https://a.test/a b.jpg"}, {0, "https://a.test/0.jpg"}};
  char u[64], *t = lv_stills_put(NULL, "paper-lanterns", a, 3, 3), *t2, *l;
  CHECK(t && !strcmp(t, "paper-lanterns\t1 https://a.test/1.jpg\t2 https://a.test/2.jpg?x=1&y\t12 https://a.test/12.webp\n"), "%s", t);
  CHECK(lv_stills_get(t, "paper-lanterns", 2, u, sizeof u) && !strcmp(u, a[1].url) && lv_stills_get(t, "paper-lanterns", 12, u, sizeof u) && !strcmp(u, a[2].url), "%s", u);
  CHECK(!lv_stills_get(t, "paper-lanterns", 3, u, sizeof u) && !u[0] && !lv_stills_get(t, "paper", 1, u, sizeof u) && !lv_stills_get(t, "lanterns", 1, u, sizeof u) && !lv_stills_get(NULL, "paper-lanterns", 1, u, sizeof u) && !lv_stills_get(t, "paper-lanterns", 1, u, 10), "not there");
  t2 = lv_stills_put(t, "paper", b, 1, 3); free(t); t = t2; // (one whose name begins as another's does)
  CHECK(t && !strncmp(t, "paper\t3 ", 8) && lv_stills_get(t, "paper-lanterns", 1, u, sizeof u) && lv_stills_get(t, "paper", 3, u, sizeof u) && !lv_stills_get(t, "paper", 1, u, sizeof u), "%s", t);
  t2 = lv_stills_put(t, "paper-lanterns", b, 1, 3); free(t); t = t2; // (looked at again: first, and only once)
  CHECK(t && !strcmp(t, "paper-lanterns\t3 https://b.test/3.jpg\npaper\t3 https://b.test/3.jpg\n"), "%s", t);
  l = lv_stills_show(t, "paper"); CHECK(l && !strcmp(l, "paper\t3 https://b.test/3.jpg") && lv_stills_get(l, "paper", 3, u, sizeof u) && !strcmp(u, b[0].url), "%s", l); free(l);
  l = lv_stills_show(t, "pape"); CHECK(!l, "%s", l);
  t2 = lv_stills_put(t, "x", bad, 3, 3); CHECK(t2 && !strcmp(t2, t), "nothing kept of those: %s", t2); free(t2);
  t2 = lv_stills_put(t, "one", a, 1, 2); free(t); t = t2; // (the one looked at longest ago goes)
  CHECK(t && !strcmp(t, "one\t1 https://a.test/1.jpg\npaper-lanterns\t3 https://b.test/3.jpg\n"), "%s", t);
  t2 = lv_stills_put("cut\t1 https://a.test/1.jpg", "two", a, 1, 9); CHECK(t2 && !strcmp(t2, "two\t1 https://a.test/1.jpg\ncut\t1 https://a.test/1.jpg\n"), "%s", t2); free(t2); // (its last line cut off)
  free(t);
}
int main(void) {
  stills();
  key("Amber lake 2", 1, "amber lake", 2);
  key("Amber lake 2", 0, "amber lake 2", 0);
  key("amber lake episode 3 english subbed", 0, "amber lake", 3);
  key("Amber-Lake \xe2\x80\x93 Episode 12 [1080p]", 1, "amber lake", 12);
  key("watch dawn chorus the animation ep 1", 1, "dawn chorus the animation", 1);
  key("Sh\xc5\x8djo\xe2\x80\x99s Ram\xc3\xba" "ne\xc3\x97Two uncensored sub", 1, "shojos ramune two", 0);
  key("dawn chorus english", 1, "dawn chorus", 0);
  key("ab 3", 1, "", 3);
  key("Harbour-Light Uncensored 11 Subbed", 1, "harbour light", 11);
  key("Iron Gate Uncensored Season 1 Subbed", 1, "iron gate", 0);
  key("Iron Gate Season 2 Episode 3", 1, "iron gate 2", 3);
  key("golden hour ova episode 2", 1, "golden hour", 2);
  key("", 1, "", 0);
  key("episode 4", 1, "episode", 4);
  split("Amber Lake Episode 8.mp4", "Amber Lake", 8);
  split("Amber-Lake no Uta \xe2\x80\x93 Episode 12 [1080p].mp4", "Amber-Lake no Uta", 12);
  split("Golden hour! Ep.3 English Subbed", "Golden hour!", 3);
  split("[Someone] Dawn Chorus - 02 [720p].mkv", "Dawn Chorus", 2);
  split("dawn_chorus_S01E04.webm", "dawn chorus", 4);
  split("Dawn Chorus EP05 HD", "Dawn Chorus", 5);
  split("Dawn Chorus (Uncensored)", "Dawn Chorus", 0);
  split("wide nine.mp4", "wide nine", 0);
  split("Iron Gate Season 2.mp4", "Iron Gate Season 2", 0);
  split("Iron Gate Season 2 Episode 3", "Iron Gate Season 2", 3);
  split("Sh\xc5\x8djo\xe2\x80\x99s Ram\xc3\xba" "ne 2", "Sh\xc5\x8djo\xe2\x80\x99s Ram\xc3\xba" "ne", 2);
  split("Episode 4", "Episode 4", 0);
  split("12.mp4", "12", 0);
  split("Summer 2019", "Summer 2019", 0);
  split("v1.5 final cut", "v1.5 final cut", 0);
  split("", "", 0);
  split("[x]", "[x]", 0);
  { char s[8]; const int e = lv_show_split("Sh\xc5\x8d Sh\xc5\x8d Sh\xc5\x8d Episode 9", s, sizeof s); CHECK(e == 9 && strlen(s) <= 7 && !strncmp(s, "Sh\xc5\x8d", 4), "cut: \"%s\" %d", s, e); }
  alike("amber lake", "Amber Lake", 1);
  alike("amber lake", "Amber Lake THE ANIMATION", 1);
  alike("amber lake", "Amber Lake: The Long Night", 1);
  alike("amber lake", "Amber Lake 2", 0);
  alike("amber lake no yoru wo", "Amber Lake no Yoru o", 1);
  alike("dawn", "Dawn Chorus", 0);
  alike("kanojo", "Kanojo wa Tonari", 0);
  alike("golden hour", "Harbour lights", 0);
  alike("juniper hill", "Juniper hall", 1); // (a letter or two apart)
  alike("", "x", 0);

  const char *k[3] = {"amber lake", "misty pier", "north wind"};
  char q[4096];
  const size_t n = lv_anilist_ask(q, sizeof q, k, 3);
  CHECK(n == strlen(q) && strstr(q, "a2:Page") && strstr(q, "\"s1\":\"misty pier\"") && strstr(q, "isAdult:true"), "%s", q);
  CHECK(!lv_anilist_ask(q, 200, k, 3), "asked with no room");
  { // (one without a banner has that of what it goes on from, the nearest kin first; a stranger's, or one of its own, isn't looked at)
#define KIN(t, b) "{\"relationType\":\"" t "\",\"node\":{\"bannerImage\":" b "}}"
#define ONE(own, kin) "{\"data\":{\"a0\":{\"media\":[{\"id\":5,\"title\":{\"romaji\":\"Amber Lake 2\",\"english\":null},\"synonyms\":[],\"genres\":[],\"coverImage\":{\"large\":\"https://img.example/2.jpg\"},\"bannerImage\":" own ",\"relations\":{\"edges\":[" kin "]}}]}}}"
    static const struct { const char *t, *want; } B[] = {
      {ONE("null", KIN("SOURCE", "\"https://img.example/s.jpg\"") "," KIN("PREQUEL", "null") "," KIN("SEQUEL", "\"https://img.example/q.jpg\"")), "https://img.example/q.jpg"},
      {ONE("null", KIN("CHARACTER", "\"https://img.example/c.jpg\"") "," KIN("OTHER", "\"https://img.example/o.jpg\"")), ""},
      {ONE("\"https://img.example/own.jpg\"", KIN("PREQUEL", "\"https://img.example/p.jpg\"")), "https://img.example/own.jpg"}, {ONE("null", "7,null"), ""}};
    const char *const kk[1] = {"amber lake 2"}; LvShow o;
    for (size_t i = 0; i < sizeof B / sizeof *B; i++) CHECK(!lv_anilist_read(B[i].t, strlen(B[i].t), kk, 1, &o) && o.id == 5 && !strcmp(o.banner, B[i].want), "%zu: \"%s\"", i, o.banner);
  }
  { const char *odd[1] = {"a\"b\\c\n"}; CHECK(lv_anilist_ask(q, sizeof q, odd, 1) && strstr(q, "\"s0\":\"abc\"}}"), "%s", q); }

  LvShow s[3];
  CHECK(!lv_anilist_read(ANI, strlen(ANI), k, 3, s), "not read");
  CHECK(s[0].id == 10 && !strcmp(s[0].title, "Amber Lake") && s[0].year == 2014 && s[0].score == 72 && s[0].episodes == 4, "%d \"%s\" %d %d %d", s[0].id, s[0].title, s[0].year, s[0].score, s[0].episodes);
  CHECK(!strcmp(s[0].genres, "Drama \xc2\xb7 Romance \xc2\xb7 Fantasy") && !strcmp(s[0].poster, "https://img.example/1.jpg") && !strcmp(s[0].banner, "https://img.example/b1.jpg"), "%s %s %s", s[0].genres, s[0].poster, s[0].banner);
  CHECK(!s[1].id && !s[2].id, "taken for another show: %d %d", s[1].id, s[2].id);
  { const char *e[1] = {"something else entirely"}; const char *t = strstr(ANI, "\"a1\":"); char one[1024]; snprintf(one, sizeof one, "{\"data\":{\"a0\":%.*s}}", (int)(strstr(t, ",\"a2\"") - t - 5), t + 5);
    CHECK(!lv_anilist_read(one, strlen(one), e, 1, s) && s[0].id == 12 && !s[0].poster[0] && !s[0].score && !s[0].year, "a plain address, or no score: %d \"%s\" %d %d", s[0].id, s[0].poster, s[0].score, s[0].year); }
  CHECK(lv_anilist_read("{\"errors\":[{\"message\":\"Too Many Requests.\"}],\"data\":null}", 58, k, 1, s) == -1, "an error taken for an answer");
  CHECK(lv_anilist_read("<html>", 6, k, 1, s) == -1, "a page taken for an answer");
  CHECK(lv_anilist_read("[]", 2, k, 1, s) == -1 && lv_hmama_show_read("<html>a browser check</html>", k[0], s) == -1, "taken for an answer");

  char u[300];
  lv_hmama_show_url(u, sizeof u, "dawn chorus");
  CHECK(strstr(u, "?s=dawn%20chorus"), "%s", u);
  lv_hmama_show_url(u, 40, "dawn chorus"); CHECK(strlen(u) < 40, "%s", u);
  { static const char *const NO[] = {"Kodomo no Harbour", "harbour-kodomo-4", "Shougakusei Lights", "The Little Girl Next Door", "Youjo Harbour"}, *const YES[] = {"Harbour Lights", "Koakuma Harbour", "The Little Comet", "Komodo Island"};
    for (size_t k = 0; k < sizeof NO / sizeof *NO; k++) CHECK(lv_never_name(NO[k]), "never: %s", NO[k]);
    for (size_t k = 0; k < sizeof YES / sizeof *YES; k++) CHECK(!lv_never_name(YES[k]), "not one of them: %s", YES[k]); }
  CHECK(!lv_hmama_show_read(MAMA, "elm street", &s[1]) && s[1].id == LV_SHOW_NEVER && !s[1].title[0], "a never-shown word in its story: %d", s[1].id);
  CHECK(!lv_hmama_show_read(MAMA, "fern valley", &s[1]) && s[1].id == LV_SHOW_NEVER, "a never-shown tag: %d", s[1].id);
  { char ln[1200], kk[128]; LvShow b; int d; lv_show_line(ln, sizeof ln, "fern valley", &s[1], 9); CHECK(lv_show_unline(ln, kk, sizeof kk, &b, &d) && b.id == LV_SHOW_NEVER, "not kept: %s", ln); }
  { const char *t = "{\"data\":{\"a0\":{\"media\":[{\"id\":5,\"title\":{\"romaji\":\"Fern Valley\"},\"genres\":[],\"tags\":[{\"name\":\"Rural\"},{\"name\":\"Loli\"}]}]}}}", *kf[1] = {"fern valley"};
    CHECK(!lv_anilist_read(t, strlen(t), kf, 1, s) && s[0].id == LV_SHOW_NEVER, "a never-shown tag: %d", s[0].id); }
  CHECK(!lv_hmama_show_read(MAMA, "asa no uta", s) && s[0].id == 77, "not by its other name: %d", s[0].id);
  CHECK(!lv_hmama_show_read(MAMA, "dawn chorus", s) && s[0].id == 77 && s[0].score == 86 && s[0].year == 2009 && s[0].episodes == 3 && !strcmp(s[0].title, "Dawn Chorus The Animation")
        && !strcmp(s[0].poster, "https://img.example/dawn&1.webp") && !strcmp(s[0].genres, "Drama \xc2\xb7 Romance"), "%d %d %d %d %s %s", s[0].id, s[0].score, s[0].year, s[0].episodes, s[0].poster, s[0].genres);
  CHECK(!lv_hmama_show_read(MAMA, "golden hour", &s[1]) && !s[1].id, "taken for another show");

  // hentaidb.xyz's catalogue: found on its front page, made small, looked through
  CHECK(!lv_hdb_cat("<script src=\"/js/a.js\"></script><script src=\"/cat-aB_9.js\"></script>", u, sizeof u) && !strcmp(u, LV_HDB "/cat-aB_9.js"), "%s", u);
  CHECK(lv_hdb_cat("<script src=\"/cat-aB_9.css\"></script><script src=\"/cat-", u, sizeof u) == -1, "%s", u);
  static char cat[40000];
  size_t cn = (size_t)snprintf(cat, sizeof cat, "self.CAT={\"v\":2,\"tags\":[\"Fantasy\",\"Shota\",\"Cute And Funny\",\"Toys\",\"Romance\",\"NTR\",\"Netorare\",\"Shoutacon\",\"Youji Play\",\"Hand Job\"],\"rows\":["
    "{\"s\":\"amber-lake\",\"t\":\"Amber {Lake}: \\\"One\\\"\",\"a\":\"/v/1/amber-lake-1/poster.webp?v=17\",\"y\":2014,\"e\":4,\"g\":[3,0,4,99,5,6],\"d\":[400,12,90,0],\"p\":3},"
    "{\"s\":\"misty-pier\",\"t\":\"Misty&#8217;s Pier\",\"a\":\"/v/2/misty/ep01.jpg\",\"y\":2020,\"e\":2,\"g\":[]},"
    "{\"s\":\"north-wind\",\"t\":\"North Wind\",\"a\":\"/v/1/north/poster.webp\",\"y\":2001,\"e\":1,\"g\":[0,1]},{\"s\":\"opal-two\",\"t\":\"Opal Two\",\"a\":\"/v/1/o/poster.webp\",\"y\":2001,\"e\":1,\"g\":[0,7]},{\"s\":\"opal-three\",\"t\":\"Opal Three\",\"a\":\"/v/1/o/poster.webp\",\"y\":2001,\"e\":1,\"g\":[8]},{\"s\":\"opal-coast\",\"t\":\"Opal Coast\",\"a\":\"/v/1/o/poster.webp\",\"y\":2001,\"e\":1,\"g\":[2]},{\"s\":\"q\",\"t\":\"Quiet Gakuen Days\",\"a\":\"\",\"y\":2001,\"e\":1,\"g\":[]}");
  for (int i = 0; i < 120; i++) cn += (size_t)snprintf(cat + cn, sizeof cat - cn, ",{\"s\":\"other-%d-zz\",\"t\":\"Zz Other Show Called %d\",\"a\":\"/v/3/o%d/cover.jpg\",\"y\":1999,\"e\":1,\"g\":[0]}", i, i, i);
  snprintf(cat + cn, sizeof cat - cn, "],\"mig\":{}};");
  int cc = 0; char *pk = lv_hdb_pack(cat, &cc);
  CHECK(pk && cc == 127, "%d in the catalogue", cc);
  if (pk) {
    LvCatShow *l; LvCatTags tg;
    const int m = lv_cat_split(pk, &l, &tg);
    CHECK(m == 122, "%d of them shown", m); // (four by their tags, one by its name)
    CHECK(l && m > 2 && !strcmp(l[0].title, "Amber {Lake}: \"One\"") && !strcmp(l[0].slug, "amber-lake") && l[0].year == 2014 && l[0].episodes == 4 && !strcmp(l[0].genres, "Fantasy \xc2\xb7 Romance \xc2\xb7 NTR") && l[0].rank == 3 && l[0].days == 0 && l[0].secs == 400 && !lv_cat_soon(&l[0]), "%s %s %d %d %s %d %d", l[0].title, l[0].slug, l[0].year, l[0].episodes, l[0].genres, l[0].rank, l[0].days);
    CHECK(tg.n == 5 && !strcmp(tg.name[0], "Fantasy") && !strcmp(tg.name[1], "Toys") && !strcmp(tg.name[2], "Romance") && !strcmp(tg.name[3], "NTR") && !strcmp(tg.name[4], "Hand Job"), "%d categories", tg.n); // (none of a word that's never shown)
    CHECK(l[0].ntags == 4 && lv_cat_has(&l[0], 1) && lv_cat_has(&l[0], 0) && lv_cat_has(&l[0], 2) && lv_cat_has(&l[0], 3) && !lv_cat_has(&l[0], 4) && !l[1].ntags && l[3].ntags == 1, "%d and %d of them", l[0].ntags, l[1].ntags); // (two names for one: once)
    lv_cat_poster(&l[0], 320, u, sizeof u); CHECK(!strcmp(u, LV_HDB "/i/320/v/1/amber-lake-1/poster.webp?v=17"), "%s", u);
    lv_cat_poster(&l[1], 320, u, sizeof u); CHECK(!u[0] && !strcmp(l[1].title, "Misty\xe2\x80\x99s Pier") && l[1].rank == 30000 && !l[1].days, "%s %s", u, l[1].title);
    int o[8];
    CHECK(lv_cat_search(l, m, "mist", o, 8) == 1 && o[0] == 1, "not found by its beginning");
    CHECK(lv_cat_search(l, m, "PIER misty", o, 8) == 1 && o[0] == 1, "not found by its words");
    CHECK(lv_cat_search(l, m, "mistys piir", o, 8) >= 1 && o[0] == 1, "not found with a letter wrong");
    CHECK(lv_cat_search(l, m, "zz", o, 8) == 8 && lv_cat_search(l, m, "zz", o, 3) == 3, "more than there's room for");
    CHECK(!lv_cat_search(l, m, "", o, 8) && !lv_cat_search(l, m, "qx", o, 8), "found for nothing");
    free(l); lv_cat_tags_free(&tg);
    free(pk);
  }
  { // what's new, by when it was put there and only of the last two years; a trailer known by its length
    static char c2[24000]; size_t n2 = (size_t)snprintf(c2, sizeof c2, "self.CAT={\"tags\":[\"Fantasy\"],\"rows\":["
      "{\"s\":\"a\",\"t\":\"Aa Soon\",\"a\":\"/v/1/a/poster.webp?v=1797292800\",\"y\":2026,\"e\":2,\"g\":[0],\"d\":[60,60],\"p\":3},"
      "{\"s\":\"b\",\"t\":\"Bb Old One\",\"a\":\"/v/1/b/poster.webp?v=1797552000\",\"y\":2014,\"e\":2,\"g\":[0],\"d\":[60,1500],\"p\":3},"
      "{\"s\":\"c\",\"t\":\"Cc New One\",\"a\":\"/v/1/c/poster.webp?v=1797033600\",\"y\":2025,\"e\":1,\"g\":[0],\"d\":[1601],\"p\":3},"
      "{\"s\":\"d\",\"t\":\"Dd No Length\",\"a\":\"/v/1/d/poster.webp?v=1\",\"y\":2026,\"e\":1,\"g\":[0],\"d\":[0]}");
    for (int i = 0; i < 120; i++) n2 += (size_t)snprintf(c2 + n2, sizeof c2 - n2, ",{\"s\":\"o-%d\",\"t\":\"Zz %d\",\"a\":\"/v/3/o%d/cover.jpg\",\"y\":1999,\"e\":1,\"g\":[0]}", i, i, i);
    snprintf(c2 + n2, sizeof c2 - n2, "]};");
    int c = 0; char *q = lv_hdb_pack(c2, &c); LvCatShow *l = NULL; LvCatTags tg;
    const int m = q ? lv_cat_split(q, &l, &tg) : 0;
    CHECK(m == 124, "%d of them", m);
    if (m == 124) {
      CHECK(lv_cat_soon(&l[0]) && !lv_cat_soon(&l[1]) && !lv_cat_soon(&l[2]) && !lv_cat_soon(&l[3]) && !lv_cat_soon(&l[9]), "%d %d %d %d", l[0].secs, l[1].secs, l[2].secs, l[3].secs);
      CHECK(l[0].days == 4 && l[1].days == 0 && l[2].days == 7 && l[3].days == 0 && l[9].days == 0, "%d %d %d %d", l[0].days, l[1].days, l[2].days, l[3].days);
    }
    if (q) { free(l); lv_cat_tags_free(&tg); } free(q);
    LvPost v; memset(&v, 0, sizeof v); v.own_w = 1280; v.own_h = 720; v.sized = 2;
    CHECK(lv_episode_rank(&v, 0) == LV_EP_GOOD, "a video as ever"); v.duration = 50; CHECK(lv_episode_rank(&v, 0) == LV_EP_BRIEF && LV_EP_BRIEF > LV_EP_GONE, "50 seconds: a trailer, by the site"); v.duration = 1500; v.brief = 1; CHECK(lv_episode_rank(&v, 0) == LV_EP_BRIEF, "by its file");
  }
  for (int t = 0; t < 3000; t++) { // (cut short, bytes changed)
    char *x = strdup(cat); const size_t l = strlen(x);
    if (t % 3 == 0) x[rand() % l] = 0; else for (int m = rand() % 6; m >= 0; m--) x[rand() % (t % 3 == 1 ? 900 : l)] = (char)(1 + rand() % 255);
    pk = lv_hdb_pack(x, &cc);
    if (pk) { if (t % 7 == 0) pk[rand() % strlen(pk)] = "\n\t\"!"[t & 3]; LvCatShow *l; LvCatTags tg; int o[8]; const int m = lv_cat_split(pk, &l, &tg); lv_cat_search(l, m, "amber lake", o, 8); if (m) lv_cat_poster(&l[m - 1], 160, u, sizeof u); for (int k = 0; k < m; k++) for (int i = 0; i < l[k].ntags; i++) CHECK(l[k].tag[i] >= 0 && l[k].tag[i] < tg.n && tg.name[l[k].tag[i]][0], "a category there isn't"); free(l); lv_cat_tags_free(&tg); }
    free(pk); free(x);
  }

  // the show's episodes, out of what a site found
  {
    char w[128];
    CHECK(lv_show_words("Amber Lake no Yoru wo The Animation", 0, w, sizeof w) && !strcmp(w, "amber lake no yoru wo"), "%s", w);
    // (the same name as other people write it; not another season, nor another show)
    CHECK(lv_show_alike("Shoujo no Yuuhi wo Miru", "Shojo no Yuhi o Miru") >= 0.95f && lv_show_alike("Harbour Nights II", "Harbour Nights 2") >= 0.95f && lv_show_alike("Tsuki to Kaze", "Tuki Kaze") >= 0.95f, "spelt another way: %.2f %.2f %.2f",
          lv_show_alike("Shoujo no Yuuhi wo Miru", "Shojo no Yuhi o Miru"), lv_show_alike("Harbour Nights II", "Harbour Nights 2"), lv_show_alike("Tsuki to Kaze", "Tuki Kaze"));
    CHECK(lv_show_alike("Harbour Nights II", "Harbour Nights") < LV_SHOW_SAME && lv_show_alike("Harbour Nights 2", "Harbour Nights 3") < LV_SHOW_SAME && lv_show_alike("Morning Garden", "Evening Garden") < LV_SHOW_SAME, "others taken for the same");
    // the sources' order: speed, by how much of the catalogue each has
    CHECK(lv_source_worth(800, 1500, 60) > lv_source_worth(800, 700, 60) && lv_source_worth(400, 700, 60) > lv_source_worth(4000, 700, 60), "the faster one first");
    CHECK(lv_source_worth(1500, 1000, 60) > lv_source_worth(300, 2400, 10), "a fast one that has little, first");
    CHECK(lv_source_worth(1200, 500, 49) > lv_source_worth(600, 1500, 22) && lv_source_worth(1200, 80, 49) < lv_source_worth(600, 1500, 22), "one that's fast enough and has more; one that would stop and start");
    CHECK(lv_source_worth(900, 0, 60) > lv_source_worth(600, 0, 20) && lv_source_worth(900, 0, 40) > lv_source_worth(7000, 0, 45), "comics: no video, by their answer and what they have");
    CHECK(lv_source_worth(-1, 900, 90) == 0 && lv_source_worth(500, -1, 90) == 0 && lv_source_worth(0, 0, 90) == 1 && lv_source_worth(20000, 0, 1) > 1, "failed, not measured, slow");
    CHECK(lv_source_worth(500, 1000, 0) == lv_source_worth(500, 1000, 30) && lv_source_worth(500, 9000, 500) == lv_source_worth(500, 2000, 100), "one that isn't known, and no more than all");
    // which of an episode's sources goes first: one the Vita plays easily before one of 1080p, that before one that isn't there yet
    { LvPost p[4]; memset(p, 0, sizeof p); for (int k = 0; k < 4; k++) { strcpy(p[k].ext, "mp4"); p[k].width = 1280; p[k].height = 720; p[k].guess = 1; }
      CHECK(!lv_post_lines(&p[0]) && lv_episode_rank(&p[0], 0) == LV_EP_GOOD && lv_episode_rank(&p[0], 1) == LV_EP_BIG, "not known: as the show's others from there");
      p[0].sized = 2; CHECK(lv_episode_rank(&p[0], 1) == LV_EP_GOOD, "looked at, and it doesn't say: taken as it is");
      p[1].own_w = 1920; p[1].own_h = 800; p[2].own_w = 854; p[2].own_h = 480; p[3].own_w = 1279; p[3].own_h = 714;
      CHECK(lv_post_lines(&p[1]) == 1080 && lv_post_lines(&p[2]) == 480 && lv_post_lines(&p[3]) == 720, "%d, %d, %d", lv_post_lines(&p[1]), lv_post_lines(&p[2]), lv_post_lines(&p[3]));
      CHECK(lv_episode_rank(&p[1], 0) == LV_EP_BIG && lv_episode_rank(&p[2], 1) == LV_EP_GOOD && lv_episode_rank(&p[3], 1) == LV_EP_GOOD, "by their own size, whatever the others are");
      p[2].ready = -1; CHECK(lv_episode_rank(&p[2], 0) == LV_EP_LATE, "a torrent to be fetched first");
      p[0].sized = 4; CHECK(lv_episode_rank(&p[0], 0) == LV_EP_BIG, "it didn't come when it was looked at: no better than a large one");
      p[3].sized = 3; CHECK(lv_episode_rank(&p[3], 0) == LV_EP_GONE, "a file that's gone");
      p[0].sized = 2; p[0].dub = 1; CHECK(lv_episode_rank(&p[0], 0) == LV_EP_DUB && LV_EP_DUB > LV_EP_GONE, "a dubbed one: after all of them"); p[0].dub = 0;
      { static const struct { const char *tags, *page; int dub; } D[] = {{"Some Show Episode 2", "https://a.example/videos/9/some-show-ep-2/", 0}, {"Some Show Episode 2 English Dubbed", "https://a.example/v/9", 1},
          {"Some Show 2", "https://a.example/videos/9/some-show-ep-2-english-dub/", 1}, {"some_show_2_dublado", NULL, 1}, {"Dublin Nights 1", "https://dubious.example/dublin-nights", 0}, {NULL, NULL, 0}};
        for (int k = 0; k < 6; k++) { LvPost q; memset(&q, 0, sizeof q); q.tags = (char *)D[k].tags; q.page = (char *)D[k].page; CHECK(lv_dub_named(&q) == D[k].dub, "dubbed or not, %d", k); } }
      LvPost t; memset(&t, 0, sizeof t); t.guess = 1; t.width = 1280; t.height = 720;
      t.from = "Group \u00b7 1080p \u00b7 52 seeders"; CHECK(lv_post_lines(&t) == 1080 && lv_episode_rank(&t, 0) == LV_EP_BIG, "a torrent by its name");
      t.from = "Group \u00b7 720p \u00b7 5 seeders"; CHECK(lv_post_lines(&t) == 720, "720p"); t.from = "Group \u00b7 4K \u00b7 5 seeders"; CHECK(lv_post_lines(&t) == 2160, "4K"); t.from = "Group \u00b7 5 seeders"; CHECK(!lv_post_lines(&t), "it doesn't say");
      static const short W[][3] = {{640, 360, 360}, {704, 396, 480}, {720, 392, 480}, {640, 480, 480}, {528, 400, 480}, {1024, 576, 540}, {960, 720, 720}, {1600, 900, 900}, {1080, 1920, 1080}, {2560, 1440, 1440}, {3840, 2160, 2160}, {320, 180, 240}};
      for (int k = 0; k < (int)(sizeof W / sizeof *W); k++) { LvPost q; memset(&q, 0, sizeof q); strcpy(q.ext, "mp4"); q.guess = 1; q.own_w = W[k][0]; q.own_h = W[k][1]; CHECK(lv_post_lines(&q) == W[k][2], "%dx%d: %d", W[k][0], W[k][1], lv_post_lines(&q)); }
    }
    { char q[16][128]; int nq = 0; while (nq < 16 && lv_show_search("Kohaku no Mizuumi", "Amber Lake|Kohaku no Mizuumi|The Lake of Amber and Gold", nq, q[nq], sizeof q[0])) nq++;
      CHECK(nq >= 5 && !strcmp(q[0], "kohaku no mizuumi") && !strcmp(q[1], "amber lake") && !strcmp(q[2], "the lake of amber and gold"), "%d: %s, %s, %s", nq, q[0], q[1], q[2]);
      for (int a = 0; a < nq; a++) for (int b = 0; b < a; b++) CHECK(strcmp(q[a], q[b]), "%s twice", q[a]); }
    CHECK(lv_show_words("Amber Lake no Yoru wo", 1, w, sizeof w) && !strcmp(w, "amber lake no"), "%s", w);
    CHECK(lv_show_words("Amber Lake", 1, w, sizeof w) && !strcmp(w, "amber") && !lv_show_words("Amber Lake", 2, w, sizeof w) && !lv_show_words("Dawn", 1, w, sizeof w), "%s", w);
    static const char *const NAME[] = {"Amber Lake 2 Subbed", "Dawn Chorus 1", "Amber Lake Episode 1", "Amber Lake: Episode 2 [1080p]", "Amber Lake 2 Episode 1 English", "Amber lake 3 a very long tale of what goes on by the water", "Elm Street", "Ambr Lake 4"};
    enum { NP = sizeof NAME / sizeof *NAME };
    for (int odd = 0; odd < 2; odd++) {
      LvPost *p = calloc(NP, sizeof *p);
      int ep[NP];
      for (int i = 0; i < NP; i++) { p[i].tags = strdup(NAME[i]); { char g[200]; snprintf(g, sizeof g, "https://site.example/%s/", NAME[i]); for (char *c = g + 21; *c; c++) if (strchr(" :[]", *c)) *c = '-'; p[i].page = strdup(g); } p[i].preview = strdup(""); p[i].sample = strdup(""); p[i].file = strdup(""); p[i].source = strdup(""); p[i].id = i + 1; }
      const int m = lv_show_episodes(odd ? "Kohaku no Mizuumi" : "Amber Lake", odd ? "Amber Lake" : NULL, p, NP, ep);
      CHECK(m == 3 && ep[0] == 1 && p[0].id == 3 && ep[1] == 2 && p[1].id == 1 && ep[2] == 3 && p[2].id == 6, "%d: %d %d %d", m, ep[0], ep[1], ep[2]);
      lv_posts_free(p, m);
    }
    CHECK(!lv_hmama_show_page(MAMA2, "Dawn Chorus", NULL, u, sizeof u) && !strcmp(u, LV_HMAMA "/tvshows/dawn/"), "%s", u);
    CHECK(!lv_hmama_show_page(MAMA2, "Nothing", "Asa no Uta", u, sizeof u) && lv_hmama_show_page(MAMA2, "Golden Hour", NULL, u, sizeof u) == -1 && !u[0], "%s", u);
    int en; LvPost *e = lv_hmama_episodes(MAMA2, &en);
    CHECK(e && en == 2 && !strcmp(e[0].page, LV_HMAMA "/episodes/dawn-chorus-episode-1/") && !strcmp(e[0].preview, "https://img.example/1.webp"), "%d", en);
    lv_posts_free(e, en);
    for (int t = 0; t < 5000; t++) {
      char *x = strdup(MAMA2); const size_t l = strlen(x);
      if (t & 1) x[rand() % l] = 0; else for (int m = rand() % 5; m >= 0; m--) x[rand() % l] = (char)(1 + rand() % 255);
      e = lv_hmama_episodes(x, &en); int ep[64]; en = lv_show_episodes("dawn chorus", "asa no uta", e, en, ep); lv_posts_free(e, en);
      lv_hmama_show_page(x, "dawn chorus", "asa no uta", u, sizeof u);
      char w2[128]; for (int q = 0; q < 4; q++) lv_show_words(x + rand() % strlen(MAMA2) % (strlen(x) + 1), q, w2, sizeof w2);
      free(x);
    }
  }
  { // what's said of a show: its other name, its story; one that says too much of somebody's age isn't shown
    const char *t = "{\"data\":{\"a0\":{\"media\":[{\"id\":5,\"title\":{\"romaji\":\"Fern Valley\",\"english\":\"The Ferns\"},\"genres\":[],\"tags\":[{\"name\":\"Rural\"}],\"description\":\"A <i>young</i> widow<br>\\n moves in.\\n(Source: X)\"}]}}}", *kf[1] = {"fern valley"};
    CHECK(!lv_anilist_read(t, strlen(t), kf, 1, s) && s[0].id == 5 && !strcmp(s[0].alt, "The Ferns") && !strcmp(s[0].title, "Fern Valley") && !strcmp(s[0].story, "A young widow moves in."), "%d %s / %s: %s", s[0].id, s[0].title, s[0].alt, s[0].story);
    const char *t2 = "{\"data\":{\"a0\":{\"media\":[{\"id\":5,\"title\":{\"romaji\":\"Fern Valley\",\"english\":null},\"genres\":[],\"tags\":[],\"description\":\"Two high school friends.\"}]}}}";
    CHECK(!lv_anilist_read(t2, strlen(t2), kf, 1, s) && s[0].id == LV_SHOW_NEVER, "a story of pupils: %d", s[0].id);
    lv_anilist_read(t, strlen(t), kf, 1, s);
  }

  // kept, and back
  char ln[1200], kk[128]; LvShow b; int day = 0;
  lv_show_line(ln, sizeof ln, "dawn chorus", &s[0], 20812);
  CHECK(lv_show_unline(ln, kk, sizeof kk, &b, &day) && !strcmp(kk, "dawn chorus") && day == 20812 && !memcmp(&b, &s[0], sizeof b), "%s", ln);
  for (size_t c = 0; c + 2 < strlen(ln); c++) { char cut[1200]; snprintf(cut, sizeof cut, "%.*s", (int)c, ln); lv_show_unline(cut, kk, sizeof kk, &b, &day); }
  { // (its own website, when that's of the kind that has its logo: kept; a line from before that was, read still)
    static const struct { const char *links, *want; } L[] = {
      {"{\"url\":\"https://x.example/a\"},{\"url\":\"https://fern-valley.af-original.com/en/\"},{\"url\":\"https://other.deregula.com/\"}", "https://fern-valley.af-original.com/en/"},
      {"{\"url\":\"https://x.example/fern.af-original.com/\"},{\"url\":null},7", ""}, {"", ""}};
    const char *const kf[1] = {"fern valley"}; char t[700]; LvShow o, c;
    for (size_t i = 0; i < sizeof L / sizeof *L; i++) {
      snprintf(t, sizeof t, "{\"data\":{\"a0\":{\"media\":[{\"id\":5,\"title\":{\"romaji\":\"Fern Valley\",\"english\":null},\"genres\":[],\"tags\":[],\"externalLinks\":[%s]}]}}}", L[i].links);
      CHECK(!lv_anilist_read(t, strlen(t), kf, 1, &o) && o.id == 5 && !strcmp(o.site, L[i].want), "%zu: \"%s\"", i, o.site);
      lv_show_line(ln, sizeof ln, kf[0], &o, 7);
      CHECK(lv_show_unline(ln, kk, sizeof kk, &c, &day) && !strcmp(c.site, L[i].want), "%s", ln);
    }
    lv_show_line(ln, sizeof ln, kf[0], &o, 7);
    char *last = strrchr(ln, '\t'); if (last) *last = 0;
    CHECK(lv_show_unline(ln, kk, sizeof kk, &c, &day) && c.id == 5 && !c.site[0], "the line as it was before: %s", ln);
    CHECK(lv_anilist_ask(q, sizeof q, k, 3) && strstr(q, "externalLinks{url}"), "asked for");
  }
  // ----- pictures from elsewhere -----
  static const char MAPE[] = "<urlset><url><loc>https://hstream.moe</loc></url><url><loc>https://hstream.moe/hentai/dawn-chorus-2</loc></url><url><loc>https://hstream.moe/hentai/misty-pier-ii-1</loc></url>"
    "<url><loc>https://hstream.moe/hentai/dawn-chorus-1</loc></url><url><loc>https://hstream.moe/hentai/amber-lake-the-animation-10</loc></url><url><loc>https://hstream.moe/hentai/Odd..Name-1</loc></url>"
    "<url><loc>https://hstream.moe/hentai/some-loli-thing-1</loc></url><url><loc>https://hstream.moe/hentai/no-number</loc></url><url><loc>https://hstream.moe/hentai/dawn-chorus-1</loc></url><url><loc>https://hstream.moe/hentai/77-1</loc></url></urlset>";
  static const char MAPM[] = "<urlset><url><loc>https://hentaimama.io/tvshows/fern-valley/</loc></url><url><loc>https://hentaimama.io/tvshows/3-ships/</loc></url></urlset>";
  { int c = 0, c2 = 0; char *pk = lv_pics_pack(MAPE, &c), *pm = lv_pics_pack(MAPM, &c2), nm[96], u[200], v[200]; unsigned eps = 0;
    CHECK(pk && c == 4 && !strcmp(pk, "77 1\namber-lake-the-animation 200\ndawn-chorus 3\nmisty-pier-ii 1\n"), "%d: %s", c, pk ? pk : "");
    CHECK(pm && c2 == 2 && !strcmp(pm, "3-ships 0\nfern-valley 0\n"), "%d: %s", c2, pm ? pm : "");
    CHECK(!lv_pics_pack("<html>none</html>", &c) && !c && !lv_pics_pack("", &c), "a list out of nothing");
    CHECK(lv_pics_find(pk, "dawn-chorus", "Something Else", NULL, nm, sizeof nm, &eps) && !strcmp(nm, "dawn-chorus") && eps == 3, "by its address: %s %x", nm, eps);
    CHECK(lv_pics_find(pk, "x", "Misty Pier 2", NULL, nm, sizeof nm, &eps) && !strcmp(nm, "misty-pier-ii"), "by its name: %s", nm);
    CHECK(lv_pics_find(pk, NULL, "Kohaku no Mizuumi", "Lake of Amber|Amber Lake", nm, sizeof nm, &eps) && !strcmp(nm, "amber-lake-the-animation") && eps == 0x200, "by its other name: %s %x", nm, eps);
    CHECK(!lv_pics_find(pk, "misty-pier", "Misty Pier", NULL, nm, sizeof nm, &eps) && !nm[0] && !eps, "another part of it: %s", nm);
    CHECK(!lv_pics_find(pk, "nope", "Copper Sky", NULL, nm, sizeof nm, &eps) && !lv_pics_find(NULL, "x", "x", NULL, nm, sizeof nm, &eps) && !lv_pics_find("", "x", "x", NULL, nm, sizeof nm, &eps), "found: %s", nm);
    { char few[8]; CHECK(!lv_pics_find(pk, "dawn-chorus", "Dawn Chorus", NULL, few, sizeof few, &eps) && !few[0], "no room"); }
    lv_pics_url(LV_PIC_WIDE, "dawn-chorus", 2, u, sizeof u); CHECK(!strcmp(u, "https://hstream.moe/images/hentai/dawn-chorus/gallery-ep-2-0-thumbnail.webp"), "%s", u);
    lv_pics_url(LV_PIC_TALL, "dawn-chorus", 1, u, sizeof u); CHECK(!strcmp(u, "https://hstream.moe/images/hentai/dawn-chorus/cover-ep-1.webp"), "%s", u);
    lv_pics_url(LV_PIC_PAGE, "fern-valley", 0, u, sizeof u); CHECK(!strcmp(u, "https://hentaimama.io/tvshows/fern-valley/"), "%s", u);
    lv_pics_url(LV_PIC_WIDE, "a/../b", 2, u, sizeof u); CHECK(!u[0], "%s", u); lv_pics_url(LV_PIC_WIDE, "", 2, u, sizeof u); CHECK(!u[0], "%s", u); lv_pics_url(LV_PIC_WIDE, "dawn-chorus", 2, u, 30); CHECK(!u[0], "%s", u);
    static const char PG[] = "<meta property=\"og:image\" content=\"https://hentaimama.io/wp-content/uploads/1/a-dtp300x750.webp\" /><span class=\"dt-se-thumb\"><img src=\"https://hentaimama.io/wp-content/uploads/1/b-dtp1280x720.webp\" srcset=\"x\">";
    lv_pics_hmama(PG, u, sizeof u, v, sizeof v);
    CHECK(!strcmp(u, "https://hentaimama.io/wp-content/uploads/1/b-dtp1280x720.webp") && !strcmp(v, "https://hentaimama.io/wp-content/uploads/1/a-dtp300x750.webp"), "%s %s", u, v);
    lv_pics_hmama("<span class=\"dt-se-thumb\"><img src=\"https://elsewhere.example/a.jpg\"><meta property=\"og:image\" content=\"https://hentaimama.io/wp-content/uploads/1/a b\">", u, sizeof u, v, sizeof v); CHECK(!u[0] && !v[0], "%s %s", u, v);
    LvShowPics p = {.name = "dawn-chorus", .eps = 0x80000003u, .wide = "https://a.example/w.webp", .ww = 450, .tall = "https://a.example/t.webp"}, q; char l2[800]; int d2 = 0;
    lv_pics_line(l2, sizeof l2, "dawn chorus", &p, 20900);
    CHECK(lv_pics_unline(l2, nm, sizeof nm, &q, &d2) && !strcmp(nm, "dawn chorus") && d2 == 20900 && !memcmp(&p, &q, sizeof p), "%s", l2);
    CHECK(!lv_pics_unline("dawn chorus\t1\t../x\t0\t\t0\t\n", nm, sizeof nm, &q, &d2) && !lv_pics_unline("", nm, sizeof nm, &q, &d2), "an odd one taken");
    srand(5);
    for (int t = 0; t < 6000; t++) {
      const char *from = t % 3 == 0 ? MAPE : t % 3 == 1 ? PG : l2; const size_t l = strlen(from), c = t & 4 ? l : (size_t)rand() % l;
      char *x = malloc(c + 1); memcpy(x, from, c); x[c] = 0;
      for (int m = rand() % 4; c && m >= 0; m--) x[(size_t)rand() % c] = (char)(1 + rand() % 255);
      if (t % 3 == 0) { int n3; char *y = lv_pics_pack(x, &n3); if (y) lv_pics_find(y, "zz", "Dawn Chorus", x, nm, sizeof nm, &eps); lv_pics_find(x, "zz", "Dawn Chorus", NULL, nm, sizeof nm, &eps); free(y); }
      else if (t % 3 == 1) lv_pics_hmama(x, u, sizeof u, v, sizeof v);
      else lv_pics_unline(x, nm, sizeof nm, &q, &d2);
      free(x);
    }
    free(pk); free(pm);
    // the other lists: HentaiOcean's (a still's address is made of the name), and two that say each still's address
    { static const char OC[] = "<urlset><url><loc>https://hentaiocean.com/explore</loc></url><url><loc>https://hentaiocean.com/watch/dawn-chorus-2</loc></url><url><loc>https://hentaiocean.com/watch/fern-valley</loc></url><url><loc>https://hentaiocean.com/watch/dawn-chorus-1</loc></url></urlset>";
      static const char WO[] = "<url><loc>https://hentaiworld.tv/videos/misty-pier-episode-2</loc><video:video><video:thumbnail_loc>https://cdn.example/2/poster.webp</video:thumbnail_loc></video:video></url>"
        "<url><loc>https://hentaiworld.tv/videos/misty-pier-episode-1</loc><video:video><video:thumbnail_loc>https://cdn.example/1/poster.webp</video:thumbnail_loc></video:video></url>"
        "<url><loc>https://hentaiworld.tv/videos/copper-sky-season-1</loc><video:video><video:thumbnail_loc>https://cdn.example/3/poster.webp</video:thumbnail_loc></video:video></url>"
        "<url><loc>https://hentaiworld.tv/videos/no-picture-episode-1</loc></url><url><loc>https://hentaiworld.tv/videos/odd-one-episode-1</loc><video:thumbnail_loc>http://cdn.example/4.webp</video:thumbnail_loc></url>";
      static const char PL[] = "<url><loc>https://hentaiplay.net/</loc></url><url>\n\t<loc>https://hentaiplay.net/amber-lake-episode-3-english/</loc>\n\t<image:image><image:loc>https://hentaiplay.net/wp-content/uploads/a.jpg</image:loc></image:image></url>";
      int n1, n2, n3; char *a = lv_pics_pack(OC, &n1), *b = lv_pics_pack(WO, &n2), *d = lv_pics_pack(PL, &n3);
      CHECK(a && n1 == 2 && !strcmp(a, "dawn-chorus 3\nfern-valley 0\n"), "%s", a ? a : "");
      CHECK(b && n2 == 2 && !strcmp(b, "copper-sky 0 https://cdn.example/3/poster.webp\nmisty-pier 3 https://cdn.example/1/poster.webp\n"), "%s", b ? b : "");
      CHECK(d && n3 == 1 && !strcmp(d, "amber-lake 4 https://hentaiplay.net/wp-content/uploads/a.jpg\n"), "%s", d ? d : "");
      CHECK(lv_pics_find(b, "x", "Misty Pier", NULL, nm, sizeof nm, &eps) && eps == 3 && lv_pics_own(b, nm, u, sizeof u) && !strcmp(u, "https://cdn.example/1/poster.webp"), "%s %s", nm, u);
      CHECK(!lv_pics_own(b, "misty", u, sizeof u) && !u[0] && !lv_pics_own(a, "dawn-chorus", u, sizeof u) && !lv_pics_own(NULL, "x", u, sizeof u) && !lv_pics_own(b, "misty-pier", u, 9), "%s", u);
      lv_pics_url(LV_PIC_OCEAN, "dawn-chorus", 2, u, sizeof u); CHECK(!strcmp(u, "https://hentaiocean.com/thumbnail/dawn-chorus-2.webp"), "%s", u);
      lv_pics_url(LV_PIC_OCEAN, "fern-valley", 0, u, sizeof u); CHECK(!strcmp(u, "https://hentaiocean.com/thumbnail/fern-valley.webp"), "%s", u);
      srand(9);
      for (int t = 0; t < 6000; t++) {
        const char *from = t % 3 == 0 ? OC : t % 3 == 1 ? WO : PL; const size_t l = strlen(from), c = t & 4 ? l : (size_t)rand() % l;
        char *x = malloc(c + 1); memcpy(x, from, c); x[c] = 0;
        for (int m = rand() % 5; c && m >= 0; m--) x[(size_t)rand() % c] = (char)(1 + rand() % 255);
        int n4; char *y = lv_pics_pack(x, &n4); if (y) { lv_pics_find(y, "zz", "Misty Pier", x, nm, sizeof nm, &eps); lv_pics_own(y, nm, u, sizeof u); lv_pics_own(x, "misty-pier", u, sizeof u); }
        free(y); free(x);
      }
      free(a); free(b); free(d); }
    // a line as it was before HentaiOcean was asked: one hstream.moe has stays, one that had none is looked for again
    CHECK(lv_pics_unline("dawn chorus\t20900\tdawn-chorus\t3\thttps://a.example/w.webp\t0\t\n", nm, sizeof nm, &q, &d2) && !q.ocean && q.eps == 3, "an older line");
    CHECK(!lv_pics_unline("dawn chorus\t20900\t\t0\t\t0\t\n", nm, sizeof nm, &q, &d2), "an older line without a picture");
    CHECK(lv_pics_unline("fern valley\t20900\tfern-valley\t0\thttps://a.example/w.webp\t0\t\t1\n", nm, sizeof nm, &q, &d2) && q.ocean == 1, "HentaiOcean's");
  }

  // answers cut short, and with any byte of them changed
  srand(3);
  for (size_t c = 0; c < sizeof ANI; c++) { char *x = malloc(c + 1); memcpy(x, ANI, c); x[c] = 0; lv_anilist_read(x, c, k, 3, s); free(x); }
  for (size_t c = 0; c < sizeof MAMA; c++) { char *x = malloc(c + 1); memcpy(x, MAMA, c); x[c] = 0; lv_hmama_show_read(x, "dawn chorus", s); free(x); }
  for (int t = 0; t < 20000; t++) {
    const char *from = t & 1 ? ANI : MAMA; const size_t l = strlen(from);
    char *x = malloc(l + 1); memcpy(x, from, l + 1);
    for (int m = rand() % 4; m >= 0; m--) x[rand() % l] = (char)(1 + rand() % 255);
    if (t & 1) lv_anilist_read(x, l, k, 3, s); else lv_hmama_show_read(x, "dawn chorus", s);
    char o[128]; int e; lv_show_key(x + rand() % l, t >> 1 & 1, o, sizeof o, &e); lv_show_split(x + rand() % l, o, 1 + (size_t)(rand() % 128)); lv_show_alike(x, o);
    free(x);
  }
  printf(fails ? "shows: %d FAILED\n" : "shows: all passed\n", fails);
  return fails != 0;
}
