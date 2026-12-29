// The manga readers (src/manga.c) against answers saved from MangaDex and E-Hentai (tests/manga/:
// MangaDex's all-ages titles, an E-Hentai Non-H gallery), and the never-shown check.
#include "../src/core/manga.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static char *slurp(const char *p, size_t *n) {
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long l = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *b = malloc(l + 1);
  if (fread(b, 1, l, f) != (size_t)l) l = 0;
  b[l] = 0;
  fclose(f);
  *n = l;
  return b;
}

int main(void) {
  // never shown
  CHECK(lv_manga_never("female:lolicon|language:english"), "e-hentai's lolicon");
  CHECK(lv_manga_never("Romance|Loli|Action"), "mangadex's Loli");
  CHECK(lv_manga_never("female:oppai loli"), "a word inside a tag");
  CHECK(!lv_manga_never("female:big breasts|parody:smiling friends|Childhood Friends"), "nothing of the kind (childhood isn't child)");

  size_t n;
  char *t = slurp("tests/manga/mangadex_list.json", &n);
  LvBook b[40];
  int total = 0, got = t ? lv_md_parse_list(t, n, b, 40, &total) : -1;
  CHECK(got >= 3 && total > 100, "mangadex list: %d of %d", got, total);
  for (int k = 0; k < got; k++) CHECK(b[k].id[0] && b[k].title[0] && !strncmp(b[k].cover, "https://uploads.mangadex.org/covers/", 36) && strstr(b[k].cover, ".256.jpg"), "a book: %s | %s", b[k].title, b[k].cover);
  if (got > 0) printf("mangadex  %d books, first: %s (%.60s)\n", got, b[0].title, b[0].tags);
  free(t);
  t = slurp("tests/manga/mangadex_feed.json", &n);
  LvChapter c[100];
  got = t ? lv_md_parse_feed(t, n, c, 100, &total) : -1;
  CHECK(got >= 1 && c[0].pages > 0 && !strncmp(c[0].label, "Chapter", 7), "feed: %d, %s", got, got > 0 ? c[0].label : "");
  free(t);
  t = slurp("tests/manga/mangadex_athome.json", &n);
  char **u = NULL;
  got = t ? lv_md_parse_pages(t, n, &u) : -1;
  CHECK(got > 5 && strstr(u[0], "/data-saver/") && !strncmp(u[0], "https://", 8), "pages: %d %s", got, got > 0 ? u[0] : "");
  if (got > 0) printf("  a page  %s\n", u[0]);
  lv_strings_free(u, got);
  free(t);
  char url[1500];
  lv_md_list_url("frieren", 1, 0, 30, url, sizeof url);
  CHECK(strstr(url, "title=frieren") && strstr(url, "contentRating[]=pornographic") && strstr(url, "offset=30"), "list url: %s", url);
  lv_md_list_url("", 0, 1, 0, url, sizeof url);
  CHECK(!strstr(url, "erotica") && strstr(url, "latestUploadedChapter"), "all-ages, latest: %s", url);

  // E-Hentai
  t = slurp("tests/manga/ehentai_list.html", &n);
  long long gids[60];
  char toks[60][16];
  got = t ? lv_eh_parse_list(t, gids, toks, 60) : -1;
  CHECK(got >= 10, "e-hentai list: %d galleries", got);
  free(t);
  lv_eh_gdata_body(gids, toks, 2, url, sizeof url);
  CHECK(strstr(url, "\"method\":\"gdata\"") && strstr(url, "\"gidlist\":[["), "gdata body: %s", url);
  t = slurp("tests/manga/ehentai_gdata.json", &n);
  got = t ? lv_eh_parse_gdata(t, n, b, 40) : -1;
  CHECK(got == 1 && b[0].pages > 0 && b[0].token[0] && !strncmp(b[0].cover, "https://", 8), "gdata: %d", got);
  if (got > 0) printf("e-hentai  %s, %d pages, %s\n", b[0].title, b[0].pages, b[0].cover);
  free(t);
  t = slurp("tests/manga/ehentai_gallery.html", &n);
  got = t ? lv_eh_parse_gallery(t, b[0].id, &u) : -1;
  CHECK(got >= 10 && strstr(u[0], "-1") && strstr(u[1], "-2"), "gallery pages: %d %s", got, got > 0 ? u[0] : "");
  lv_strings_free(u, got);
  free(t);
  t = slurp("tests/manga/ehentai_page.html", &n);
  char img[600];
  CHECK(t && lv_eh_parse_page(t, img, sizeof img) == 0 && !strncmp(img, "http", 4), "the picture: %s", img);
  char nl[64];
  CHECK(t && lv_eh_parse_reload(t, nl, sizeof nl) == 0 && nl[0], "the reload key: %s", nl);
  free(t);
  lv_eh_list_url("english", 2, url, sizeof url);
  CHECK(strstr(url, "f_cats=993") && strstr(url, "page=2") && strstr(url, "lolicon"), "e-hentai url: %s", url);

  // other sources: a gallery's own tags are checked, a "related" block's aren't
  {
    char **u = NULL;
    const char *ok = "<div class=\"info\"><a href=\"/tag/milf/\">milf</a></div><div class=\"gthumb\"><img data-src=\"https://i.example/1/1t.jpg\"></div>"
                     "<div class=\"related_galleries\"><a href=\"/tag/shotacon/\">shotacon</a></div>";
    int got = lv_ms_parse_gallery(MS_HENTAIFOX, ok, &u);
    CHECK(got != -2, "a related gallery's tag blocked this one");
    lv_strings_free(u, got);
    const char *bad = "<div class=\"info\"><a href=\"/tag/lolicon/\">lolicon</a></div><div class=\"related\"></div>";
    CHECK(lv_ms_parse_gallery(MS_HENTAIFOX, bad, &u) == -2, "its own tag must block it");
    // Manhwa18: pages under /chapters/ or /uploads/
    const char *ch = "<img class=\"logo\" src=\"/images/logo.png\"><img data-src=\"https://img01.manhwa18.cc/uploads/1/1/1-5.jpg\"><img src=\"https://img22.manhwa18.cc/chapters/2/0/2-5.jpg\">";
    got = lv_ms_parse_pages(MS_MANHWA18, ch, &u);
    CHECK(got == 2, "manhwa18 pages: %d", got);
    lv_strings_free(u, got);
  }
  // ComicPorn (an IMHentai-family gallery site): its list, and a gallery's pages from its server and folder
  { // (a page of which all is left out: counted, so it isn't taken for an empty one)
    const unsigned was = lv_ms_left_out(); LvBook b[2];
    const int n = lv_ms_parse_list(MS_HENTAIFOX, "<a href=\"/gallery/77/\" title=\"A loli\"><img src=\"https://x.example/77/cover.jpg\"></a>", b, 2);
    CHECK(n == 0 && lv_ms_left_out() == was + 1, "%d books, %u left out", n, lv_ms_left_out() - was);
  }
  { // (AsmHentai: its English list, a search without that word, and the language each card says)
    char u[400]; LvBook b[4];
    lv_ms_list_url(MS_ASMHENTAI, "english", 3, u, sizeof u);
    CHECK(!strcmp(u, "https://asmhentai.com/language/english/?page=3"), "%s", u);
    lv_ms_list_url(MS_ASMHENTAI, "amber lake english", 1, u, sizeof u);
    CHECK(!strcmp(u, "https://asmhentai.com/search/?q=amber+lake&page=1") || !strcmp(u, "https://asmhentai.com/search/?q=amber%20lake&page=1"), "%s", u);
    lv_ms_list_url(MS_HENTAIFOX, "amber lake english", 1, u, sizeof u);
    CHECK(strstr(u, "english") != NULL, "the others look for it: %s", u);
#define CARD(id, lang, name) "<div class=\"cl\"><a href=\"/language/" lang "/\"><img class=\"flag\" src=\"/images/x.png\" /></a></div><div class=\"image\"><a href=\"/g/" id "/\"><img class=\"lazy\" data-src=\"//images.asmhentai.com/1/" id "/thumb.jpg\" alt=\"" name "\" /></a></div><h2><a href=\"/g/" id "/\">" name "</a></h2>"
    const int n = lv_ms_parse_list(MS_ASMHENTAI, "<nav><a href=\"/language/french/\">French</a></nav>" CARD("12", "english", "Amber Lake") CARD("13", "japanese", "Amber Lake Two") CARD("14", "english", "Amber Lake Three"), b, 4);
#undef CARD
    CHECK(n == 3 && !lv_ms_foreign(MS_ASMHENTAI, &b[0]) && lv_ms_foreign(MS_ASMHENTAI, &b[1]) && !lv_ms_foreign(MS_ASMHENTAI, &b[2]) && !lv_ms_foreign(MS_HENTAIFOX, &b[1]), "%d books, whose language", n);
  }
  {
    char **u = NULL;
    LvBook bk[64];
    t = slurp("tests/manga/comicporn_list.html", &n);
    int got = t ? lv_ms_parse_list(MS_COMICPORN, t, bk, 64) : 0;
    CHECK(got >= 15 && !strncmp(bk[0].id, "/gallery/", 9) && !strncmp(bk[0].cover, "https://", 8), "comicporn list: %d", got);
    free(t);
    t = slurp("tests/manga/comicporn_gallery.html", &n);
    got = t ? lv_ms_parse_gallery(MS_COMICPORN, t, &u) : 0;
    CHECK(got >= 5 && strstr(u[0], ".comicporn.xxx/") && strstr(u[0], "/1."), "comicporn pages: %d", got);
    if (got > 0) lv_strings_free(u, got);
    free(t);
  }
  // a webtoon's strip with its size: bands about a page's shape; a plain page stays one
  { // strips whose page doesn't say how big they are: cut once it's known; and pages in Manga18fx's newer folder
    const char *pg = "<img src=\"https://img01.manga18fx.com/online/3905/148/1-9.jpg\"><img src=\"https://img01.manga18fx.com/chapters/3/2.jpg\"><img src=\"https://img01.manga18fx.com/x/3.jpg\">";
    char **u = NULL, base[700];
    int n = lv_ms_parse_pages(MS_MANGA18FX, pg, &u), k, rows, total;
    CHECK(n == 2 && strstr(u[0], "/online/"), "the newer folder: %d", n);
    const int size[2][2] = {{1440, 10000}, {0, 0}};
    n = lv_strips_cut(&u, n, size);
    CHECK(n == 6 && lv_band_of(u[4], base, sizeof base, &k, &rows, &total) && k == 4 && rows == 2000 && total == 10000 && !strcmp(base, "https://img01.manga18fx.com/online/3905/148/1-9.jpg"), "cut: %d", n);
    CHECK(!strchr(u[5], '#'), "one whose size isn't known");
    const int none[6][2] = {{0}};
    CHECK(lv_strips_cut(&u, n, none) == 6, "cut twice"); // (cut already: as they are)
    lv_strings_free(u, n);
  }
  {
    char **u = NULL;
    const char *st = "<img src=\"/assets/images/chapters/x/chapter-1/0001.webp\" width=\"700\" height=\"900\">"
                     "<img src=\"/assets/images/chapters/x/chapter-1/reader-strip-0002.jpg\" width=\"700\" height=\"23450\">";
    int got = lv_ms_parse_pages(MS_HWEBTOON, st, &u);
    CHECK(got == 1 + 23, "strip bands: %d", got);
    char base[300]; int k = -1, rows = 0, total = 0;
    CHECK(got > 2 && !strstr(u[0], "#lvband") && lv_band_of(u[2], base, sizeof base, &k, &rows, &total) && k == 1 && rows == 1020 && total == 23450
          && !strcmp(base, "https://hentaiwebtoon.com/assets/images/chapters/x/chapter-1/reader-strip-0002.jpg"), "band: %s", got > 2 ? u[2] : "");
    CHECK(!lv_band_of("https://a.example/1.jpg", base, sizeof base, &k, &rows, &total), "a plain page");
    lv_strings_free(u, got);
  }
  // ---- the sources added on 2026-12-29 (manga_more.h), on made-up answers in the shape of theirs ----
  {
    LvBook k[8]; LvChapter c[8]; char **u = NULL, a[600];
    int g;
    // Omega Scans: JSON all through
    lv_ms_list_url(MS_OMEGA, "red hat", 2, a, sizeof a);
    CHECK(strstr(a, "https://api.omegascans.org/query?page=2&") && (strstr(a, "query_string=red%20hat") || strstr(a, "query_string=red+hat")), "omega's list: %s", a);
    g = lv_ms_parse_list(MS_OMEGA, "{\"data\":[{\"id\":78,\"title\":\"A Red Hat\",\"thumbnail\":\"https://media.example.net/a.webp\",\"description\":\"<p>Hats.</p>\"},{\"id\":79,\"title\":\"Other\",\"thumbnail\":\"https://media.example.net/b.webp\",\"description\":\"A loli in it\"}]}", k, 8);
    CHECK(g == 1 && !strcmp(k[0].title, "A Red Hat") && strstr(k[0].id, "series_id=78") && !strcmp(k[0].cover, "https://media.example.net/a.webp"), "omega's books: %d, %s", g, g ? k[0].id : "");
    g = lv_ms_parse_chapters(MS_OMEGA, "{\"data\":[{\"chapter_name\":\"Chapter 2\",\"chapter_slug\":\"chapter-2\",\"price\":0,\"series\":{\"series_slug\":\"a-red-hat\"}},{\"chapter_name\":\"Chapter 3\",\"chapter_slug\":\"chapter-3\",\"price\":25,\"series\":{\"series_slug\":\"a-red-hat\"}},{\"chapter_name\":\"Chapter 1\",\"chapter_slug\":\"chapter-1\",\"price\":0,\"series\":{\"series_slug\":\"a-red-hat\"}}]}", k[0].id, c, 8);
    CHECK(g == 2 && !strcmp(c[0].id, "/chapter/a-red-hat/chapter-1") && !strcmp(c[1].label, "Chapter 2"), "omega's chapters, what costs left out: %d, %s", g, g > 0 ? c[0].id : "");
    g = lv_ms_parse_pages(MS_OMEGA, "{\"chapter\":{\"chapter_data\":{\"images\":[\"https://media.example.net/1.jpg\",\"https://media.example.net/2.jpg\"]}}}", &u);
    CHECK(g == 2 && !strcmp(u[1], "https://media.example.net/2.jpg"), "omega's pages: %d", g);
    lv_strings_free(u, g); u = NULL;
    // TOONTOP: links in its list, JSON in its search
    lv_ms_list_url(MS_TOONTOP, "red", 1, a, sizeof a);
    CHECK(!strncmp(a, "https://api.toontop.io/titles/search?q=red&", 43), "toontop's search: %s", a);
    g = lv_ms_parse_list(MS_TOONTOP, "{\"data\":{\"items\":[{\"url\":\"/titles/r8G6-red-hat\",\"name\":\"Red Hat\",\"cover\":\"https://c.example.net/1.webp\",\"summary\":\"x\",\"genres\":[{\"name\":\"Adult\"}]},{\"url\":\"/titles/r9-x\",\"name\":\"X\",\"cover\":\"https://c.example.net/2.webp\",\"summary\":\"x\",\"genres\":[{\"name\":\"Shota\"}]}]}}", k, 8);
    CHECK(g == 1 && !strcmp(k[0].id, "/titles/r8G6-red-hat") && !strcmp(k[0].tags, "Adult"), "toontop's books: %d", g);
    // Hentai18: its chapters lie beside its books
    g = lv_ms_parse_list(MS_HENTAI18, "<a href=\"/read-hentai/red-hat\" title=\"Red Hat\"><img src=\"https://hentai18.net/c/1.jpg\" alt=\"Red Hat\"></a><a href=\"/read-hentai/red-hat-chapter-2-ch992\" title=\"Red Hat Chapter 2\">Chapter 2</a>", k, 8);
    CHECK(g == 1 && !strcmp(k[0].id, "/read-hentai/red-hat"), "hentai18's books: %d, %s", g, g ? k[0].id : "");
    g = lv_ms_parse_chapters(MS_HENTAI18, "<a href=\"https://hentai18.net/read-hentai/red-hat-chapter-12-5-ch994\">x</a><a href=\"/read-hentai/red-hat-chapter-2-ch992\">x</a><a href=\"/read-hentai/blue-hat-chapter-1-ch1\">x</a>", "/read-hentai/red-hat", c, 8);
    CHECK(g == 2 && !strcmp(c[0].label, "Chapter 2") && !strcmp(c[1].label, "Chapter 12.5"), "hentai18's chapters: %d, %s, %s", g, g > 0 ? c[0].label : "", g > 1 ? c[1].label : "");
    g = lv_ms_parse_chapters(MS_HENTAI18, "<a href=\"/read-hentai/red-hat-oneshot-ch15\">x</a>", "/read-hentai/red-hat", c, 8);
    CHECK(g == 1 && !strcmp(c[0].label, "Chapter 1"), "a short one: %d", g);
    // Hentai20 and RawDEX
    g = lv_ms_parse_chapters(MS_HENTAI20, "<div class=\"mgen\"><a href=\"/genres/adult/\">Adult</a></div><div id=\"chapterlist\"><ul><li><a href=\"https://hentai20.io/red-hat-chapter-10/\">x</a></li><li><a href=\"https://hentai20.io/red-hat-chapter-9/\">x</a></li></ul></div><a href=\"https://hentai20.io/other-chapter-1/\">x</a>", "/manga/red-hat/", c, 8);
    CHECK(g == 2 && !strcmp(c[0].label, "Chapter 9") && !strcmp(c[1].id, "/red-hat-chapter-10/"), "hentai20's chapters: %d", g);
    CHECK(lv_ms_parse_chapters(MS_HENTAI20, "<div class=\"mgen\"><a href=\"/genres/x/\">Loli</a></div><div id=\"chapterlist\"><ul><li><a href=\"https://hentai20.io/red-hat-chapter-10/\">x</a></li></ul></div>", "/manga/red-hat/", c, 8) == -2, "not that one");
    g = lv_ms_parse_chapters(MS_RAWDEX, "<a href=\"https://rawdex.net/manga/red-hat/077/\">x</a><a href=\"https://rawdex.net/manga/red-hat/3/\">x</a><a href=\"https://rawdex.net/manga/blue-hat/1/\">x</a>", "/manga/red-hat/", c, 8);
    CHECK(g == 2 && !strcmp(c[0].label, "Chapter 3") && !strcmp(c[1].label, "Chapter 77"), "rawdex's chapters: %d", g);
    // the galleries: EAHentai, HenTalk, 2Hentai
    g = lv_ms_parse_pages(MS_EAHENTAI, "<dt>Tags</dt><dd><a>Big Hats</a></dd><dt>Pages</dt><dd>3</dd><img src=\"https://i.example.net/galleries/9/thumbnail/image1t.jpg\"><a href=\"/a/9/2\">x</a>", &u);
    CHECK(g == 3 && !strcmp(u[2], "https://i.example.net/galleries/9/image3.webp"), "eahentai's pages: %d", g);
    lv_strings_free(u, g > 0 ? g : 0); u = NULL;
    CHECK(lv_ms_parse_pages(MS_EAHENTAI, "<dt>Tags</dt><dd><a>Lolicon</a></dd><img src=\"https://i.example.net/galleries/9/thumbnail/image1t.jpg\"><a href=\"/a/9/2\">x</a>", &u) == -2, "not that one either");
    g = lv_ms_parse_pages(MS_HENTALK, "x gallery:{id:18908,hash:\"1826bd1a2b93\",tags:[{namespace:\"tag\",name:\"Busty\"}],images:[{filename:\"001.png\",pageNumber:1},{filename:\"002.png\",pageNumber:2}]}", &u);
    CHECK(g == 2 && !strcmp(u[1], "https://hentalk.pw/image/1826bd1a2b93/2"), "hentalk's pages: %d, %s", g, g > 1 ? u[1] : "");
    lv_strings_free(u, g > 0 ? g : 0); u = NULL;
    g = lv_ms_parse_list(MS_HENTALK, "<a href=\"/g/18837?q=hat\"><img src=\"/image/18/1?type=cover\" alt=\"Red Hat\"><h2>Red Hat</h2></a>", k, 8);
    CHECK(g == 1 && !strncmp(k[0].id, "/g/18837", 8), "hentalk's books: %d", g);
    g = lv_ms_parse_list(MS_2HENTAI, "<a href=\"/read/417742/red-hat\"><img src=\"https://i.2hentai.com/m/1/cover.webp\" alt=\"[Who] Red Hat \u2014 cover\"></a><a href=\"/read/random\">x</a>", k, 8);
    CHECK(g == 1 && !strcmp(k[0].title, "[Who] Red Hat"), "2hentai's books: %d, %s", g, g ? k[0].title : "");
    g = lv_ms_parse_pages(MS_2HENTAI, "<script>{\"numberOfPages\":12,\"image\":{\"contentUrl\":\"https://i.2hentai.com/m/2026/02_23/417713/001.webp\"}}</script><a href=\"/tag/hats\">hats</a>", &u);
    CHECK(g == 12 && !strcmp(u[11], "https://i.2hentai.com/m/2026/02_23/417713/012.webp"), "2hentai's pages: %d", g);
    lv_strings_free(u, g > 0 ? g : 0); u = NULL;
    // (nothing to go by, or cut short: no pages, and nothing falls over)
    static const int NEW[] = {MS_HENTAI20, MS_HENTAI18, MS_OMEGA, MS_TOONTOP, MS_EAHENTAI, MS_2HENTAI, MS_HENTALK, MS_RAWDEX};
    static const char *const ODD[] = {"", "<html></html>", "{", "{\"data\":", "[]", "gallery:{id:1,hash:\"12", "\"contentUrl\":\"https://i.x", "<a ", "<a href=\"/read/", "id=\"chapterlist\"><a href=\"x-chapter-"};
    for (int s_ = 0; s_ < 8; s_++) for (size_t o = 0; o < sizeof ODD / sizeof *ODD; o++) {
      CHECK(lv_ms_parse_list(NEW[s_], ODD[o], k, 8) <= 0 && lv_ms_parse_chapters(NEW[s_], ODD[o], "/x/y", c, 8) <= 0, "%s: \"%s\"", LV_MSRC[NEW[s_]].name, ODD[o]);
      u = NULL; g = lv_ms_parse_pages(NEW[s_], ODD[o], &u);
      CHECK(g <= 0, "%s: pages of \"%s\": %d", LV_MSRC[NEW[s_]].name, ODD[o], g);
      if (g > 0) lv_strings_free(u, g);
    }
  }
  printf(fails ? "%d FAILED\n" : "manga: all passed\n", fails);
  return fails != 0;
}
