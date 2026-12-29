// Where a show's own logo is to be had (src/core/logos.c), on this PC: the list of those looked at, which pages carry one, and what
// such a page names, on made-up pages of the three kinds: as they come, their addresses written every way pages write them, the wrong
// pictures beside the right one, and all of it cut short and damaged (run it under ASan).
//   cc tests/logos_test.c src/core/logos.c -o logos_test && ./logos_test
#include "../src/core/logos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *of(const char *html, const char *page) { static char u[300]; return lv_logo_of(html, page, u, sizeof u) ? u : "-"; }
#define IS(html, page, want) do { const char *g = of(html, page); CHECK(!strcmp(g, want), "%s: %s, not %s", page, g, want); } while (0)

int main(void) {
  char u[300]; int foreign = 7;
  CHECK(lv_logo_known(128986, u, sizeof u, &foreign) && !strncmp(u, "https://", 8) && !foreign, "one of the list: %s", u);
  CHECK(lv_logo_known(100231, u, sizeof u, &foreign) && foreign, "one in Japanese letters");
  char again[300]; CHECK(lv_logo_known(100476, again, sizeof again, NULL) && !strcmp(u, again), "the comic it's made of has the same");
  CHECK(!lv_logo_known(0, u, sizeof u, &foreign) && !lv_logo_known(-1, u, sizeof u, &foreign) && !lv_logo_known(1, u, sizeof u, &foreign), "not on it");
  CHECK(!lv_logo_known(128986, u, 20, &foreign), "no room for it");

  static const char *const YES[] = {"https://manta.net/en/series/made-up?seriesId=1", "https://www.tappytoon.com/en/book/made-up", "https://made-up.af-original.com", "https://made-up.af-original.jp/", "https://made-up.deregula.com/en/", "https://made-up.cf-anime.com/", "https://made-up.w-anime.com/"};
  static const char *const NO[] = {"", "http://manta.net/en/series/1", "https://manta.net", "https://manta.net/", "https://notmanta.net/x", "https://manta.net.example.org/x", "https://af-original.com/", "https://example.org/?u=https://made-up.af-original.com/", "https://xaf-original.com/", "https://made-up.af-original.com/a b", "https://made-up.af-original.com/\"x", "ftp://made-up.af-original.com/"};
  for (size_t k = 0; k < sizeof YES / sizeof *YES; k++) CHECK(lv_logo_page(YES[k]), "one that has it: %s", YES[k]);
  for (size_t k = 0; k < sizeof NO / sizeof *NO; k++) CHECK(!lv_logo_page(NO[k]), "none: %s", NO[k]);
  CHECK(!lv_logo_page(NULL), "no address");

  // a show's website
  const char *P = "https://made-up.af-original.com";
  IS("<img src=\"https://made-up.af-original.com/wp/img/logo.png\">", P, "https://made-up.af-original.com/wp/img/logo.png");
  IS("<img src='/wp/img/logo.png'>", P, "https://made-up.af-original.com/wp/img/logo.png");
  IS("<img src=\"//made-up.af-original.com/a/titleLogo.webp?v=2\">", P, "https://made-up.af-original.com/a/titleLogo.webp");
  IS("<img src=\"img/logo.png\">", "https://made-up.af-original.com/en/", "https://made-up.af-original.com/en/img/logo.png");
  IS("<img src=\"./img/logo.png\">", "https://made-up.af-original.com/en/", "https://made-up.af-original.com/en/img/logo.png");
  IS("<img src=\"../wp/logo_en.png\">", "https://made-up.af-original.com/en/", "https://made-up.af-original.com/wp/logo_en.png");
  IS("<img src=\"../../../wp/logo.png\">", "https://made-up.af-original.com/en/", "https://made-up.af-original.com/wp/logo.png");
  IS("<img src=\"/a/logo.png\"><img src=\"/a/logo_en.png\">", P, "https://made-up.af-original.com/a/logo_en.png"); // (the English one first)
  IS("<img src=\"/a/logo.png\">", "https://made-up.af-original.com/" LV_LOGO_OF, "https://made-up.af-original.com/a/logo.png"); // (as it's asked for)
  // (the shops', the makers' and the channels'; another site's; one that isn't a picture that can be clear)
  IS("<img src=\"/a/logo_twitter.png\"><img src=\"/a/footer_logo.png\"><img src=\"https://example.org/logo.png\"><img src=\"/a/logo.jpg\"><img src=\"/logo/one.png\"><a href=\"/logo\">logo</a>", P, "-");
  IS("<p>nothing here</p>", P, "-");
  // a comic's page: JSON in it, its quotes escaped or not
  IS("{\"image\":{\"title\":{\"downloadUrl\":\"https://cdn.example.org/title-1.png\"}}}", "https://manta.net/en/series/x", "https://cdn.example.org/title-1.png");
  IS("x\\\"title\\\":{\\\"downloadUrl\\\":\\\"https:\\/\\/cdn.example.org\\/t.webp\\\"}", "https://manta.net/en/series/x", "https://cdn.example.org/t.webp");
  IS("{\"title\":\"A name\",\"title\":{\"downloadUrl\":\"https:\\u002F\\u002Fcdn.example.org\\u002Ft.png?a=1\\u0026b=2\"}}", "https://manta.net/en/series/x", "https://cdn.example.org/t.png?a=1&b=2");
  IS("{\"logo/title\":{\"url\":\"https://cdn.example.org/l.png\"}}", "https://www.tappytoon.com/en/book/x", "https://cdn.example.org/l.png");
  IS("{\"title\":{\"downloadUrl\":\"http://cdn.example.org/l.png\"}}", "https://manta.net/en/series/x", "-"); // (not in the clear)
  IS("{\"title\":{\"downloadUrl\":\"javascript:alert(1)\"}}", "https://manta.net/en/series/x", "-");
  IS("{\"title\":{\"downloadUrl\":\"https://cdn.example.org/l.png\"}}", "https://example.org/", "-"); // (nobody's page)
  CHECK(!lv_logo_of(NULL, P, u, sizeof u) && !lv_logo_of("x", NULL, u, sizeof u) && !lv_logo_of("<img src=\"/a/logo.png\">", P, u, 10), "nothing to read, no room");

  static const char *const PAGE[][2] = {
    {"<html><img src=\"../a/logo.png\"><img src='//made-up.af-original.com/logo_en.png?x'><script>\\\"logo\\\"</script></html>", "https://made-up.af-original.com/en/a/"},
    {"{\"title\":{\"downloadUrl\":\"https:\\u002F\\u002Fcdn.example.org\\u002Ft.png\"}}", "https://manta.net/en/series/x"},
    {"{\"logo/title\":{\"url\":\"https:\\/\\/cdn.example.org/l.png\"}}", "https://www.tappytoon.com/en/book/x"}};
  unsigned s = 9;
  for (int k = 0; k < 3; k++) for (int go = 0; go < 4000; go++) {
    const size_t n = strlen(PAGE[k][0]), m = go < (int)n ? (size_t)go : n;
    char *c = malloc(m + 1); memcpy(c, PAGE[k][0], m); c[m] = 0;
    if (go >= (int)n) for (int i = 0; i < 1 + go % 4; i++) { s = s * 1103515245u + 12345; c[(s >> 8) % m] = "\"\\/.<>'{}: u\1\x80l"[(s >> 20) % 16]; }
    if (lv_logo_of(c, PAGE[k][1], u, sizeof u)) CHECK(!strncmp(u, "https://", 8) && strlen(u) < sizeof u && !strpbrk(u, " \"<>\n"), "an address: %s", u);
    free(c);
  }
  printf(fails ? "logos: %d FAILED\n" : "logos: all good\n", fails);
  return fails != 0;
}
