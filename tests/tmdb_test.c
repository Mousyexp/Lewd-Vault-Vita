// A show's logo by way of The Movie Database (src/core/tmdb.c), its answers made up here: no network.
#include "../src/core/tmdb.c"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define SHORT "0123456789abcdef0123456789ABCDEF"
#define LONG "eyJhbGciOiJIUzI1NiJ9.eyJhdWQiOiJtYWRlLXVwLWZvci1hLXRlc3QifQ.abc-DEF_0123456789"
static int say_st; static char asked[400], said[600];
int lv_http_req(LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err) {
  (void)h; (void)max; (void)cancel; (void)err;
  snprintf(asked, sizeof asked, "%s", url); snprintf(said, sizeof said, "%s", rq->headers ? rq->headers[0] : "");
  *out = (uint8_t *)strdup("{}"); *n = 2;
  return say_st;
}
#define ONE(type, id, nm, orig, date, g) "{\"media_type\":\"" type "\",\"id\":" id ",\"adult\":true,\"genre_ids\":[" g "],\"name\":\"" nm "\",\"title\":\"" nm "\",\"original_name\":\"" orig "\",\"original_title\":\"" orig "\",\"first_air_date\":\"" date "\",\"release_date\":\"" date "\"}"
int main(void) {
  char p[400], u[400]; const char *err = NULL;
  CHECK(lv_tmdb_fits(SHORT) == 1 && lv_tmdb_fits(LONG) == 2 && !lv_tmdb_fits("") && !lv_tmdb_fits("0123") && !lv_tmdb_fits("0123456789abcdef0123456789ABCDEG") && !lv_tmdb_fits("eyJ.a.b") && !lv_tmdb_fits(LONG "\r\nHost: x"), "keys");
  // what's asked
  const char *of = "tmdb:2021|Copper Sky: The Tale|\u94dc\u306e\u7a7a|Copper";
  CHECK(lv_tmdb_search(of, 0, p, sizeof p) && !strcmp(p, "search/multi?include_adult=true&query=Copper%20Sky%3A%20The%20Tale"), "%s", p);
  CHECK(lv_tmdb_search(of, 1, p, sizeof p) && strstr(p, "query=%E9%93%9C") && !lv_tmdb_search(of, 2, p, sizeof p) && !lv_tmdb_search("tmdb:0|A", 1, p, sizeof p) && !lv_tmdb_search("https://x|y", 0, p, sizeof p) && !lv_tmdb_search(of, 0, p, 50), "its names");
  lv_tmdb_url("tv/7/images?x=1", SHORT, u, sizeof u); CHECK(!strcmp(u, "https://api.themoviedb.org/3/tv/7/images?x=1&api_key=" SHORT), "%s", u);
  lv_tmdb_url("tv/7/images?x=1", LONG, u, sizeof u); CHECK(!strcmp(u, "https://api.themoviedb.org/3/tv/7/images?x=1"), "%s", u);
  lv_tmdb_auth(LONG, u, sizeof u); CHECK(!strcmp(u, "Authorization: Bearer " LONG), "%s", u);
  lv_tmdb_auth(SHORT, u, sizeof u); CHECK(!u[0], "%s", u);
  // the one it is
#define PICK(list) (p[0] = 0, lv_tmdb_pick("{\"results\":[" list "]}", strlen("{\"results\":[" list "]}"), of, p, sizeof p))
  CHECK(PICK(ONE("person", "1", "Copper Sky: The Tale", "x", "2021-01-01", "16") "," ONE("tv", "2", "Copper Sky", "x", "2021-01-01", "16") "," ONE("tv", "3", "Copper sky - the tale!", "x", "2021-05-01", "18,16")) && !strcmp(p, "tv/3/images?include_image_language=en,ja,null"), "by its name: %s", p);
  CHECK(PICK(ONE("movie", "4", "Something", "\u94dc\u306e\u7a7a", "2022-01-01", "16")) && !strncmp(p, "movie/4/", 8), "by its own letters: %s", p);
  CHECK(!PICK(ONE("tv", "5", "Copper Sky: The Tale", "x", "2021-01-01", "18")), "people play it");
  CHECK(!PICK(ONE("tv", "6", "Copper Sky: The Tale", "x", "2009-01-01", "16")), "another year's");
  CHECK(PICK(ONE("tv", "6", "Copper Sky: The Tale", "x", "", "16")), "no year said");
  CHECK(!PICK(ONE("tv", "7", "Copper Sky: The Tale", "Copper Sky Loli", "2021-01-01", "16")), "never shown");
  CHECK(!PICK("") && !PICK("7,null,{}") && !lv_tmdb_pick("<html>", 6, of, p, sizeof p) && !lv_tmdb_pick("{\"results\":7}", 13, of, p, sizeof p) && !lv_tmdb_pick("[]", 2, of, p, sizeof p), "nothing");
  CHECK(!same("", "", 0) && !same("a", "a", 1) && same("A-b!", "ab", 2) && !same("ab", "abc", 3) && !same("abc", "ab", 2), "the same name");
  // its logo
#define L(f, l, w) "{\"file_path\":\"" f "\",\"iso_639_1\":" l ",\"width\":" w "}"
#define LOGO(list) (u[0] = 'x', lv_tmdb_logo("{\"logos\":[" list "]}", strlen("{\"logos\":[" list "]}"), u, sizeof u))
  CHECK(LOGO(L("/ja.png", "\"ja\"", "900") "," L("/none.png", "null", "900") "," L("/en.svg", "\"en\"", "900") "," L("/en.png", "\"en\"", "900") "," L("/en2.png", "\"en\"", "900")) && !strcmp(u, "https://image.tmdb.org/t/p/w500/en.png"), "%s", u);
  CHECK(LOGO(L("/ja.png", "\"ja\"", "900") "," L("/none.png", "null", "900")) && strstr(u, "/none.png"), "%s", u);
  CHECK(!LOGO(L("/ja.png", "\"ja\"", "40") "," L("/a/../b.png", "\"en\"", "900") "," L("x.png", "\"en\"", "900") "," L("/@evil.png", "\"en\"", "900")) && !u[0], "%s", u);
  CHECK(!LOGO("") && !lv_tmdb_logo("<", 1, u, sizeof u) && !lv_tmdb_logo("{\"logos\":null}", 14, u, sizeof u), "none");
  // the key looked at
  say_st = 200; CHECK(lv_tmdb_check(NULL, SHORT, NULL, &err) == 1 && !strcmp(asked, "https://api.themoviedb.org/3/authentication?api_key=" SHORT) && !said[0], "%s", asked);
  CHECK(lv_tmdb_check(NULL, LONG, NULL, &err) == 1 && !strstr(asked, "eyJ") && strstr(said, LONG), "%s / %s", asked, said);
  say_st = 401; CHECK(lv_tmdb_check(NULL, SHORT, NULL, &err) == 0, "refused");
  say_st = 500; CHECK(lv_tmdb_check(NULL, SHORT, NULL, &err) == -1 && err, "down"); say_st = 200; asked[0] = 0; CHECK(!lv_tmdb_check(NULL, "nonsense", NULL, &err) && !asked[0], "not a key: nothing's asked");
  printf(fails ? "%d FAILED\n" : "tmdb: all passed\n", fails);
  return fails != 0;
}
