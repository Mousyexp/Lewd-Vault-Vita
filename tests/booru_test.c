// The Browser's site readers against answers saved from the real sites (tests/booru/*.json, from
// each kind's all-ages site), and the JSON reader on its own.
#include "../src/core/booru.h"
#include "../src/core/json.h"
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

// (an e621-kind site, as one added by hand would be: the kind is still read)
static LvSite E6 = {"e621", BK_E621, "https://e621.net", NULL, 1, 0, NULL, NULL, NULL};
static const LvSite *site(const char *name) {
  if (!strcmp(name, "e621")) return &E6;
  for (int k = 0; k < LV_NSITES; k++) if (!strcmp(LV_SITES[k].name, name)) return &LV_SITES[k];
  return NULL;
}

static void check_kind(const char *file, const LvSite *s, int want) {
  char p[256];
  snprintf(p, sizeof p, "tests/booru/%s.json", file);
  size_t n = 0;
  char *t = slurp(p, &n);
  CHECK(t, "%s missing", p);
  if (!t) return;
  int count = 0;
  LvPost *posts = lv_booru_parse(s, t, n, LV_R_ALL, &count);
  CHECK(posts && count == want, "%s: %d posts, not %d", file, count, want);
  for (int i = 0; i < count; i++) {
    LvPost *q = &posts[i];
    CHECK(q->id > 0, "%s: id", file);
    CHECK(!strncmp(q->preview, "https://", 8) && !strncmp(q->sample, "https://", 8) && !strncmp(q->file, "https://", 8), "%s: urls %s | %s | %s", file, q->preview, q->sample, q->file);
    // (Danbooru has a size between the preview and the sample, for a big card; the others here don't)
    CHECK(strcmp(file, "danbooru") ? !q->mid : q->mid && strstr(q->mid, "/720x720/") && !strncmp(q->mid, "https://", 8), "%s: larger: %s", file, q->mid ? q->mid : "none");
    CHECK(q->ext[0], "%s: ext", file);
    CHECK(q->tags[0], "%s: tags", file);
    CHECK(q->rating & LV_R_ALL, "%s: rating", file);
  }
  printf("%-9s %d posts, first: %lld %s %dx%d score %d\n  preview %s\n  sample  %s\n", file, count, posts[0].id, posts[0].ext, posts[0].width, posts[0].height, posts[0].score, posts[0].preview, posts[0].sample);
  // only the ratings asked for
  int none = 0;
  LvPost *x = lv_booru_parse(s, t, n, LV_R_EXPLICIT, &none);
  CHECK(none == 0, "%s: an explicit-only filter on all-ages posts keeps %d", file, none);
  lv_posts_free(x, none);
  lv_posts_free(posts, count);
  free(t);
}

// (the sites' own small clips: how many of them have one, each a whole address of a video, no two the same)
static int clips(const LvPost *p, int c, const char *of) {
  int n = 0;
  for (int k = 0; p && k < c; k++) {
    if (!p[k].clip) continue;
    n++;
    CHECK(!strncmp(p[k].clip, "https://", 8) && strstr(p[k].clip, of) && !strpbrk(p[k].clip, " <>\"'") && !strstr(p[k].clip, "&amp;"), "card %d's clip: %s", k, p[k].clip);
    for (int j = 0; j < k; j++) CHECK(!p[j].clip || strcmp(p[j].clip, p[k].clip), "cards %d and %d have the same clip", j, k);
  }
  return n;
}

// The clip and GIF sites (clip_sites.h), each by a card or two of its own shape, made up
static const LvSite *named(const char *name) { for (int k = 0; k < LV_NBUILTIN; k++) if (!strcmp(LV_SITES[k].name, name)) return &LV_SITES[k]; return NULL; }
static void clip_one(const char *site, const char *text, int want, const char *file, const char *page, const char *tag, const char *ext) {
  const LvSite *s = named(site);
  int n = 0;
  LvPost *p = s ? lv_booru_parse(s, text, strlen(text), LV_R_ALL, &n) : NULL;
  CHECK(p && n == want, "%s: %d posts, not %d", site, n, want);
  if (p && n > 0) {
    CHECK(!strcmp(p[0].file, file), "%s: its file %s", site, p[0].file);
    CHECK(!strcmp(p[0].page, page), "%s: its page %s", site, p[0].page);
    CHECK(strstr(p[0].tags, tag) != NULL, "%s: its tags %s", site, p[0].tags);
    CHECK(!strcmp(p[0].ext, ext) && !strncmp(p[0].preview, "https://", 8) && p[0].width > 0, "%s: %s, %s", site, p[0].ext, p[0].preview);
  }
  for (int k = 0; k < n; k++) CHECK(!strstr(p[k].tags, "school") && !strstr(p[k].tags, "teen"), "%s: %s", site, p[k].tags);
  lv_posts_free(p, n);
  // (cut short anywhere, and broken: read or not, nothing falls over)
  for (size_t l = strlen(text); s && l > 7; l -= 7) { char *t = malloc(l + 1); memcpy(t, text, l); t[l] = 0; p = lv_booru_parse(s, t, l, LV_R_ALL, &n); lv_posts_free(p, n); free(t); }
}
// (added 2026-12-29: Gelbooru by its own pages, Nozomi, Kusowanka, Pixiv; the card sites' pages with tags and a file of their own)
static void pic_sites_test(void) {
  char u[2048], f[600];
  int n = 0;
  { // Gelbooru: with a key its API, without one its pages
    const LvSite *s = named("Gelbooru");
    lv_booru_url_ex(s, "red_hat", LV_R_ALL, LV_SORT_LATEST, 0, "", 2, u, sizeof u);
    CHECK(s->needs_key == 2 && strstr(u, "page=post&s=list&tags=red_hat") && strstr(u, "&pid=42"), "its own pages: %s", u);
    lv_booru_url_ex(s, "red_hat", LV_R_ALL, LV_SORT_LATEST, 0, "2 1", 2, u, sizeof u);
    CHECK(strstr(u, "s=post&q=index") && strstr(u, "api_key=1"), "its API: %s", u);
#define GELP(id, md5, title, cls) "<article class=\"thumbnail-preview\"><a id=\"p" id "\" href=\"x\"><img src=\"https://img4.gelbooru.com/thumbnails/42/64/thumbnail_" md5 ".jpg\" title=\" " title " \" alt=\"x\" class=\"" cls "\"/></a></article>"
    const char *t = "<html><body>" GELP("11", "4264aa00", "1girl red_hat score:3 rating:explicit", "") GELP("12", "4264bb00", "1girl loli score:1 rating:explicit", "") GELP("13", "4264cc00", "1girl blue_hat video score:9 rating:general", "webm") "</body></html>";
    LvPost *p = lv_booru_parse(s, t, strlen(t), LV_R_ALL, &n);
    CHECK(n == 2 && p[0].id == 11 && p[0].score == 3 && p[0].rating == LV_R_EXPLICIT && !strcmp(p[0].sample, "https://img4.gelbooru.com/samples/42/64/sample_4264aa00.jpg") && lv_file_asks(p[0].file), "a picture: %d, %s, %s", n, n ? p[0].sample : "", n ? p[0].file : "");
    CHECK(n == 2 && p[1].id == 13 && !strcmp(p[1].ext, "mp4") && !strcmp(p[1].file, "https://img4.gelbooru.com/images/42/64/4264cc00.mp4") && !lv_file_asks(p[1].file) && strstr(p[1].tags, "blue_hat"), "a clip: %s", n == 2 ? p[1].file : "");
    lv_posts_free(p, n);
    p = lv_booru_parse(s, t, strlen(t), LV_R_GENERAL, &n);
    CHECK(n == 1, "by rating: %d", n);
    lv_posts_free(p, n);
    for (size_t l = strlen(t); l > 5; l -= 5) { char *c = malloc(l + 1); memcpy(c, t, l); c[l] = 0; p = lv_booru_parse(s, c, l, LV_R_ALL, &n); lv_posts_free(p, n); free(c); }
    CHECK(!lv_file_find("https://gelbooru.com/index.php?page=post&s=view&id=11", "<a href=\"https://img4.gelbooru.com/images/42/64/4264aa00.png\" target=\"_blank\" style=\"font-weight: bold;\">Original image</a>", f, sizeof f) && !strcmp(f, "https://img4.gelbooru.com/images/42/64/4264aa00.png"), "its own file: %s", f);
    CHECK(lv_file_find("https://gelbooru.com/index.php?page=post&s=view&id=11", "<html></html>", f, sizeof f) != 0, "none there");
  }
  { // Nozomi: numbers, four bytes each; each post's own JSON
    const LvSite *s = named("Nozomi");
    lv_booru_url(s, "red_hat", LV_R_ALL, LV_SORT_LATEST, 2, u, sizeof u);
    CHECK(strstr(u, "/nozomi/red_hat.nozomi#lv-part:") && strstr(u, "@"), "a tag's list: %s", u);
    lv_booru_url(s, "", LV_R_ALL, LV_SORT_HOT, 1, u, sizeof u);
    CHECK(strstr(u, "/index-Popular.nozomi#lv-part:"), "what's popular: %s", u);
    const char list[12] = {2, 0, 0, 1, 2, 0, 0, 2, 0, 0, 0, 0};
    LvPost *p = lv_booru_parse(s, list, sizeof list, LV_R_ALL, &n);
    CHECK(n == 2 && p[0].id == 33554433 && !strcmp(p[0].page, "https://nozomi.la/post/33554433.html") && lv_site_checks_items(s), "two of them: %d", n);
#define NOZ(tag, kind) "{\"artist\":[{\"tag\":\"someone\"}],\"general\":[{\"tag\":\"" tag "\"},{\"tag\":\"smile\"}],\"imageurls\":[{\"dataid\":\"00112233445566778899aabbccddeeff\",\"type\":\"" kind "\",\"is_video\":\"\",\"width\":800,\"height\":600}]}"
    CHECK(n == 2 && lv_item_check(s, &p[0], NOZ("red_hat", "jpg")) == 1 && !strcmp(p[0].tags, "someone red_hat smile") && p[0].width == 800 && strstr(p[0].file, "/f/ef/00112233445566778899aabbccddeeff"), "one: %s [%s]", n ? p[0].file : "", n ? p[0].tags : "");
    CHECK(n == 2 && lv_item_check(s, &p[1], NOZ("loli", "jpg")) == 0 && lv_item_check(s, &p[1], "{}") == 0 && lv_item_check(s, &p[1], "") == 0, "not these");
    lv_posts_free(p, n);
  }
  { // Kusowanka: tags are on each one's page
    const LvSite *s = named("Kusowanka");
    lv_booru_url(s, "blue_hat", LV_R_ALL, LV_SORT_LATEST, 3, u, sizeof u);
    CHECK(!strcmp(u, "https://kusowanka.com/search/?q=blue+hat&page=3") || !strcmp(u, "https://kusowanka.com/search/?q=blue%20hat&page=3"), "its search: %s", u);
    const char *t = "<div class=\"box_thumb\"><a href=\"/post/71/\" data-bg=\"https://thumbs.kusowanka.com/a/71.jpg\"></a></div><div class=\"box_thumb\"><a class=\"box_preview video\" href=\"/post/72/\" data-bg=\"https://thumbs.kusowanka.com/a/72.jpg\"></a></div>";
    LvPost *p = lv_booru_parse(s, t, strlen(t), LV_R_ALL, &n);
    CHECK(n == 1 && p[0].id == 71 && !strcmp(p[0].page, "https://kusowanka.com/post/71/"), "its list: %d", n);
#define KUSO(tag) "<div class='tags_list'><a href=\"/tag/" tag "/\">x</a><a href=\"/artist/some-one/\">y</a></div><div class=\"expand\" data-width=\"900\" data-height=\"700\" data-type=\"png\"></div><img src=\"https://img.kusowanka.com/samples/a/71.jpg\">"
    CHECK(n == 1 && lv_item_check(s, &p[0], KUSO("blue-hat")) == 1 && !strcmp(p[0].tags, "blue_hat some_one") && !strcmp(p[0].file, "https://img.kusowanka.com/original/a/71.png") && p[0].width == 900, "its page: %s [%s]", n ? p[0].file : "", n ? p[0].tags : "");
    CHECK(n == 1 && lv_item_check(s, &p[0], KUSO("loli")) == 0 && lv_item_check(s, &p[0], "") == 0, "not that");
    lv_posts_free(p, n);
  }
  { // Pixiv: what anyone sees without an account
    const LvSite *s = named("Pixiv");
    lv_booru_url(s, "red_hat", LV_R_ALL, LV_SORT_LATEST, 2, u, sizeof u);
    CHECK(strstr(u, "/ajax/search/illustrations/red%20hat?word=red%20hat&") && strstr(u, "p=2"), "its search: %s", u);
#define PIX(id, tag, title) "{\"id\":\"" id "\",\"title\":\"" title "\",\"url\":\"https://i.pximg.net/c/250x250/img-master/img/2026/12/29/15/04/25/" id "_p0_square1200.jpg\",\"tags\":[\"" tag "\",\"hat\"],\"userName\":\"Some One\",\"width\":1000,\"height\":1400,\"xRestrict\":0,\"aiType\":1}"
    const char *t = "{\"error\":false,\"body\":{\"illust\":{\"data\":[" PIX("9001", "\u5973\u306e\u5b50", "Hat") "," PIX("9002", "\u30ed\u30ea", "x") "," PIX("9003", "x", "\u5c0f\u5b66\u751f") "]}}}";
    LvPost *p = lv_booru_parse(s, t, strlen(t), LV_R_ALL, &n);
    CHECK(n == 1 && p[0].id == 9001 && !strcmp(p[0].sample, "https://i.pximg.net/img-master/img/2026/12/29/15/04/25/9001_p0_master1200.jpg") && lv_file_asks(p[0].file), "its answer, without the two: %d, %s", n, n ? p[0].sample : "");
    CHECK(n && !lv_file_find(p[0].file, "{\"error\":false,\"body\":{\"urls\":{\"regular\":\"https://i.pximg.net/a.jpg\",\"original\":\"https:\\/\\/i.pximg.net\\/img-original\\/img\\/9001_p0.png\"}}}", f, sizeof f) && !strcmp(f, "https://i.pximg.net/img-original/img/9001_p0.png"), "its own file: %s", f);
    lv_posts_free(p, n);
  }
  { // Hanimu: only ever asked for a show; what its words say isn't for here is left out, a dub is known for one
    const LvSite *s = named("Hanimu");
    CHECK(s && lv_site_episodes(s) && lv_site_shows_only(s) && lv_site_shows_only(named("Debrid")) && !lv_site_shows_only(named("HStream")), "it has no list of its own");
    lv_booru_url(s, "Copper Sky", LV_R_ALL, 0, 1, u, sizeof u);
    CHECK(!strcmp(u, "https://hanimu.tv/api/v1/videos?q=Copper%20Sky&limit=60&offset=0") || !strcmp(u, "https://hanimu.tv/api/v1/videos?q=Copper+Sky&limit=60&offset=0"), "its search: %s", u);
    lv_booru_url(s, "", LV_R_ALL, 0, 1, u, sizeof u);
    CHECK(!u[0], "nothing to look for, and it's asked: %s", u);
    size_t l; char *t = slurp("tests/booru/hanimu_videos.json", &l);
    LvPost *p = lv_booru_parse(s, t, l, LV_R_ALL, &n);
    CHECK(t && p && n == 3, "%d of its ten", n);
    for (int k = 0; k < n; k++) { char w[80]; snprintf(w, sizeof w, "https://hanimu.tv/hentai/copper-sky-%d", k + 1); CHECK(!strcmp(p[k].page, w), "the %d. of them: %s", k + 1, p[k].page); }
    CHECK(n == 3 && !strcmp(p[0].file, "https://hanimu.tv/stream/copper-sky-1/master.m3u8") && !strcmp(p[0].ext, "mp4") && p[0].duration == 995 && p[0].width == 1280 && p[0].height == 720 && p[0].sized == 2 && p[0].mid && strstr(p[0].tags, "copper_sky_1 red_hats outdoor_sex") == p[0].tags, "the first: %s [%s] %dx%d", n ? p[0].file : "", n ? p[0].tags : "", n ? p[0].width : 0, n ? p[0].height : 0);
    CHECK(n == 3 && p[1].height == 480 && !p[0].dub && !p[1].dub && p[2].dub, "a smaller one, and a dub");
    lv_posts_free(p, n);
    for (size_t c = l; c > 97; c -= 97) { char *x = malloc(c + 1); memcpy(x, t, c); x[c] = 0; p = lv_booru_parse(s, x, c, LV_R_ALL, &n); lv_posts_free(p, n); free(x); }
    free(t);
  }
  { // Hentai.yoga: as Hanimu; the file's address goes by the picture's, and there are smaller ones
    const LvSite *s = named("Hentai.yoga");
    CHECK(s && lv_site_episodes(s) && lv_site_shows_only(s), "it has no list of its own");
    lv_booru_url(s, "Copper Sky", LV_R_ALL, 0, 1, u, sizeof u);
    CHECK(!strcmp(u, "https://hentai.yoga/search?s=Copper%20Sky") || !strcmp(u, "https://hentai.yoga/search?s=Copper+Sky"), "its search: %s", u);
    lv_booru_url(s, "", LV_R_ALL, 0, 1, u, sizeof u);
    CHECK(!u[0], "nothing to look for, and it's asked: %s", u);
    size_t l; char *t = slurp("tests/booru/hentaiyoga_search.html", &l), nm[200];
    LvPost *p = lv_booru_parse(s, t, l, LV_R_ALL, &n);
    CHECK(t && p && n == 3, "%d of its ten", n);
    for (int k = 0; k < n; k++) {
      char w[120];
      lv_post_name(&p[k], nm, sizeof nm);
      snprintf(w, sizeof w, "Copper sky episode %d", k + 1); CHECK(!strcmp(nm, w), "the %d. of them is called %s", k + 1, nm);
      snprintf(w, sizeof w, "https://hentai-series.hentai.yoga/11111111-2222-3333-4444-55555555555%d/play_720p.mp4", k + 1); CHECK(!strcmp(p[k].file, w), "its file: %s", p[k].file);
    }
    CHECK(n == 3 && p[0].duration == 1027 && p[1].duration == 3723 && p[0].height == 720 && p[0].sized == 2 && !strcmp(p[0].ext, "mp4"), "%d s, %d s", n ? p[0].duration : 0, n > 1 ? p[1].duration : 0);
    CHECK(n && !lv_video_fallback(p[0].file, f, sizeof f) && strstr(f, "/play_480p.mp4") && !lv_video_fallback(f, u, sizeof u) && strstr(u, "/play_360p.mp4") && lv_video_fallback(u, f, sizeof f), "its smaller ones: %s, %s", f, u);
    CHECK(n && !lv_video_few(p[0].file, f, sizeof f) && strstr(f, "/play_360p.mp4"), "the one for a preview: %s", f);
    CHECK(n && !lv_hyoga_show_url(p[0].page, u, sizeof u) && !strcmp(u, "https://hentai.yoga/series/episodes/copper-sky"), "its show's page: %s", u);
    CHECK(lv_hyoga_show_url("https://hentai.yoga/series/episodes/copper-sky", u, sizeof u) == -1 && !u[0] && lv_hyoga_show_url(NULL, u, sizeof u) == -1 && (!n || lv_hyoga_show_url(p[0].page, u, 30) == -1), "a page that's no episode's, or too long a name: %s", u);
    CHECK(t && lv_hyoga_cut(t) && !lv_hyoga_cut("<a class=\"x episode-card\">"), "a search that shows as many as it can");
    lv_posts_free(p, n);
    for (size_t c = l; c > 31; c -= 31) { char *x = malloc(c + 1); memcpy(x, t, c); x[c] = 0; p = lv_booru_parse(s, x, c, LV_R_ALL, &n); lv_posts_free(p, n); free(x); }
    free(t);
  }
  { // the episode sites: tags and a file off each one's page
    struct { const char *site, *page, *file, *tag, *bad; } T[] = {
      {"HStream", "<title>Some Show - 3</title><a href=\"https://hstream.moe/search?tags%5B0%5D=big-hats\">x</a><a href=\"https://str.example.net/2023/Some.Show/E03/eng.ass\">subs</a>", "https://str.example.net/2023/Some.Show/E03/x264.720p.mp4", "big_hats", "<a href=\"https://hstream.moe/search?tags%5B0%5D=loli\">x</a><a href=\"https://str.example.net/2023/Some.Show/E03/eng.ass\">subs</a>"},
      {"HentaiBros", "<article class=\"post-1 post type-post hentry category-x tag-red-hats-new tag-smile\"><div data-item=\"{&quot;sources&quot;:[{&quot;src&quot;:&quot;https:\\/\\/v.example.net\\/a b\\/3.mp4&quot;}]}\"></div></article>", "https://v.example.net/a%20b/3.mp4", "red_hats", "<article class=\"post-1 post hentry tag-shota\"><div data-item=\"{&quot;sources&quot;:[{&quot;src&quot;:&quot;https:\\/\\/v.example.net\\/3.mp4&quot;}]}\"></div></article>"}};
    for (int k = 0; k < 2; k++) {
      const LvSite *s = named(T[k].site);
      LvPost p = {.id = 1, .preview = strdup(""), .sample = strdup(""), .file = strdup(""), .page = strdup("https://x.example/some-show-episode-3"), .source = strdup(""), .tags = strdup("some_show_episode_3"), .from = strdup("")};
      CHECK(s && lv_site_episodes(s) && lv_item_check(s, &p, T[k].page) == 1 && strstr(p.tags, T[k].tag) && !strcmp(p.file, T[k].file), "%s: %s [%s]", T[k].site, p.file, p.tags);
      CHECK(lv_item_check(s, &p, T[k].bad) == 0, "%s: that one isn't shown", T[k].site);
      lv_post_let(&p);
    }
    lv_booru_url(named("Hentaverse"), "Some Show 2!", LV_R_ALL, 0, 1, u, sizeof u);
    CHECK(strstr(u, "/some-show-2"), "by its name: %s", u);
  }
}
static void clip_sites_test(void) {
  char u[2048], t[4000];
  int nev = 0;
  clip_one("PornoGifs", "<article class=\"card\" data-id=\"7\" data-mp4=\"https://pornogifs.net/u/7.mp4\"><img src=\"https://pornogifs.net/u/7-poster.jpg\" width=\"320\" height=\"240\" alt=\"Amber walk\"><h2 class=\"card-title\"><a href=\"https://pornogifs.net/amber-walk/\">Amber walk</a></h2></article>"
           "<article class=\"card\" data-id=\"8\" data-mp4=\"https://pornogifs.net/u/8.mp4\"><img src=\"https://pornogifs.net/u/8-poster.jpg\" alt=\"Teen something\"><h2 class=\"card-title\"><a href=\"https://pornogifs.net/no/\">x</a></h2></article>",
           1, "https://pornogifs.net/u/7.mp4", "https://pornogifs.net/amber-walk/", "amber walk", "mp4");
  clip_one("GifPornTube", "<div class=\"th\"><a href=\"https://www.gifporntube.com/gifs/12.html\"><video title=\"Copper Sky\" data-webm=\"https://www.gifporntube.com/m/5/511f.webm\" data-mp4=\"https://www.gifporntube.com/m/5/.mp4\" poster=\"https://www.gifporntube.com/t/511f.jpg\"></video></a><div class=\"th-tags\"><a href=\"https://www.gifporntube.com/search/big-hat/page1.html\">big hat</a></div></div>"
           "<div class=\"th\"><a href=\"https://www.gifporntube.com/gifs/13.html\"><video title=\"Another\" data-webm=\"https://www.gifporntube.com/m/6/6.webm\" poster=\"https://www.gifporntube.com/t/6.jpg\"></video></a><a href=\"https://www.gifporntube.com/search/schoolgirl/page1.html\">schoolgirl</a></div>",
           1, "https://www.gifporntube.com/m/5/511f.mp4", "https://www.gifporntube.com/gifs/12.html", "big_hat", "mp4");
  clip_one("Free-Hentai", "<article class=\"va-card va-card-video post-1 tag-red-hat tag-hentai\"><a class=\"va-card-media\" href=\"https://free-hentai.com/hentai-gifs/red-hat/\"><img src=\"https://free-hentai.com/wp-json/x/v1/redgifs/abc/stream?quality=poster\" alt=\"Red hat\"><span class=\"va-runtime\">1:05</span></a></article>"
           "<article class=\"va-card post-2 tag-hat\"><a class=\"va-card-media\" href=\"https://free-hentai.com/photos/a/\"><img src=\"https://free-hentai.com/a.jpg\" alt=\"A photo\"></a></article>",
           1, "https://free-hentai.com/wp-json/x/v1/redgifs/abc/stream?quality=sd", "https://free-hentai.com/hentai-gifs/red-hat/", "red_hat", "mp4");
  clip_one("ThatPervert", "<div class=\"postContainer\" id=\"postContainer42\"><h2 class=\"taglist\"><b><a title=\"hentai gif\" href=\"/tag/a\">x</a></b><b><a title=\"Blue Hat\" href=\"/tag/b\">x</a></b></h2><video><source src=\"//img1.thatpervert.com/pics/post/webm/a-42.webm\"><source src=\"//img1.thatpervert.com/pics/post/mp4/a-42.mp4\"></video><img src=\"//img1.thatpervert.com/pics/post/static/a-42.jpeg\"><a href=\"/post/42\">link</a></div>",
           1, "https://img1.thatpervert.com/pics/post/mp4/a-42.mp4", "https://thatpervert.com/post/42", "blue_hat", "mp4");
  clip_one("HardcoreGify", "<div class=\"post-holder\"><a class=\"post-thumbnail\" href=\"https://hardcoregify.com/gif/a-hat/\"><img class=\"\" src=\"https://cdn.hardcoregify.com/9/a-hat-thumbnail.jpg\" alt=\"A hat &amp; more\" width=\"500\" height=\"373\"></a><a href=\"https://hardcoregify.com/tag/green-hat/\">x</a></div>",
           1, "https://cdn.hardcoregify.com/9/a-hat.gif", "https://hardcoregify.com/gif/a-hat/", "green_hat", "gif");
  clip_one("Whentai", "<a href=\"https://whentai.com/view/9/a-big-hat\" rel=\"bookmark\" class=\"lazy lazy-item th\" data-bg=\"x\" data-ratio=\"1.5\" data-thumb=\"https://media.whentai.com/u/9400.jpg\" data-type=\"gif\" data-gif=\"https://media.whentai.com/hd/u/9.gif?e=1&amp;st=2\"></a><a href=\"/tags/grey-hat\" rel=\"tag\">x</a>",
           1, "https://media.whentai.com/hd/u/9.gif?e=1&st=2", "https://whentai.com/view/9/a-big-hat", "grey_hat", "gif");
  { // HentaiGifz: its GIF's true name and its tags are on its own page
    const LvSite *s = named("HentaiGifz");
    const char *list = "<article class=\"post-item \"><a href=\"https://hentaigifz.com/hat-3/\"><img class=\"lazyload\" src=\"https://cdn.hentaigifz.com/77/hat-thumbnail.jpg\" alt=\"Hat number three\" width=\"550\" height=\"336\"></a></article>";
    clip_one("HentaiGifz", list, 1, "https://cdn.hentaigifz.com/77/hat.gif", "https://hentaigifz.com/hat-3/", "hat number", "gif");
    CHECK(s && lv_site_checks_items(s) && !lv_site_checks_items(named("Whentai")), "whose pages are read for a list");
    int n = 0;
    LvPost *p = lv_booru_parse(s, list, strlen(list), LV_R_ALL, &n);
    CHECK(n == 1 && lv_item_check(s, &p[0], "<meta content=\"https://cdn.hentaigifz.com/77/hat-scaled.webp\"><a href=\"https://hentaigifz.com/tag/teen/\">menu</a><article><img src=\"https://cdn.hentaigifz.com/77/hat-true.gif\"><a href=\"https://hentaigifz.com/tag/white-hat/\">x</a></article><article class=\"post-item\"><a href=\"https://hentaigifz.com/tag/teen/\">y</a></article>") == 1
          && !strcmp(p[0].file, "https://cdn.hentaigifz.com/77/hat-true.gif") && !strcmp(p[0].tags, "white_hat"), "its page: %s [%s]", n ? p[0].file : "", n ? p[0].tags : "");
    CHECK(n == 1 && lv_item_check(s, &p[0], "<article><a href=\"https://hentaigifz.com/tag/school-girl/\">x</a></article>") == 0, "its page's own tags count");
    lv_posts_free(p, n);
  }
  { // HentaiGif.org: its list says no tags: asked for by itself, all at once. Its lists are sent for
    const LvSite *s = named("HentaiGif");
#define HG_CARD(slug, no, name) "<div class=\"item-post grid-item gif-item\"> <a href=\"https://hentaigif.org/" slug "/\" data-format=\".webp\"><img src=\"https://hentaigif.org/content/gifs/s/hentai/" no "_min.jpg\" alt=\"" name "\"></a></div>"
    const char *list = HG_CARD("a-hat", "11", "a hat") HG_CARD("no-hat", "12", "no hat") HG_CARD("teen-hat", "13", "teen hat") HG_CARD("gone-hat", "14", "gone hat");
    int n = 0;
    CHECK(s && lv_site_asks_more(s) && !lv_site_asks_more(named("Whentai")) && !lv_site_checks_items(s), "asks for more");
    LvPost *p = lv_booru_parse(s, list, strlen(list), LV_R_ALL, &n);
    CHECK(n == 3 && !strcmp(p[0].file, "https://hentaigif.org/content/gifs/s/hentai/11_min.webp") && !strcmp(p[0].sample, p[0].file) && strstr(p[0].preview, "11_min.jpg") && !strcmp(p[0].ext, "webp") && !p[0].tags[0], "its list: %d", n);
    CHECK(lv_list_asks(s, p, n, 0, u, sizeof u) && !strcmp(u, "https://hentaigif.org/wp-json/wp/v2/posts?per_page=100&_fields=link,title,class_list&slug=a-hat,no-hat,gone-hat") && !lv_list_asks(s, p, n, 1, t, sizeof t), "one address for all: %s", u);
    CHECK(lv_list_hears(s, u, p, &n, "<html>") != 0 || n == 3, "no answer to go by");
    CHECK(lv_list_hears(s, u, p, &n, "[{\"link\":\"https://hentaigif.org/no-hat/\",\"title\":{\"rendered\":\"no hat\"},\"class_list\":[\"post\",\"category-loli\"]},"
                                      "{\"link\":\"https://hentaigif.org/a-hat/\",\"title\":{\"rendered\":\"a hat\"},\"class_list\":[\"post\",\"category-big-hat\",\"category-red\"]}]") == 0
          && n == 1 && !strcmp(p[0].tags, "big_hat red animated"), "what's never shown, and what it says nothing of, are out: %d [%s]", n, n ? p[0].tags : "");
    lv_list_sift(s, p, &n);
    CHECK(n == 1 && !lv_list_asks(s, p, n, 0, u, sizeof u), "nothing more to ask for");
    lv_posts_free(p, n);
    // (many at once: more than one address, each one's asked for once)
    char *many = calloc(1, 60000);
    for (int k = 0; k < 90; k++) sprintf(many + strlen(many), HG_CARD("hat-number-%d-and-a-few-words-more", "%d", "hat"), k, k);
    p = lv_booru_parse(s, many, strlen(many), LV_R_ALL, &n);
    int asks = 0, named_ = 0;
    while (lv_list_asks(s, p, n, asks, u, sizeof u)) { asks++; for (const char *c = u; (c = strstr(c, "hat-number-")); c++) named_++; CHECK(strlen(u) <= 1801, "too long: %d", (int)strlen(u)); }
    CHECK(n == 90 && asks == 2 && named_ == 90, "%d in %d", named_, asks);
    lv_posts_free(p, n);
    free(many);
    lv_booru_url(s, "big_hat", 15, LV_SORT_LATEST, 2, u, sizeof u); lv_booru_url(s, "", 15, LV_SORT_TOP, 1, t, sizeof t);
    CHECK(!strcmp(u, "https://hentaigif.org/wp-admin/admin-ajax.php#lv-form:action=pogination_builder&currentPage=1&sortingMode=date&searchQuery=big+hat&categoryId=&modelId=&button=next")
          && strstr(t, "&currentPage=0&sortingMode=views&searchQuery=&"), "a search that's sent: %s, %s", u, t);
    const char *sent = "{\"html\":\"<div class=\\\"item-post grid-item\\\"> <a href=\\\"https:\\/\\/hentaigif.org\\/b-hat\\/\\\" data-format=\\\".gif\\\"><img src=\\\"https:\\/\\/hentaigif.org\\/content\\/gifs\\/s\\/hentai\\/21_min.jpg\\\" alt=\\\"b &#8211; hat\\\"><\\/a><\\/div>\",\"nextPage\":true}";
    p = lv_booru_parse(s, sent, strlen(sent), LV_R_ALL, &n);
    CHECK(n == 1 && !strcmp(p[0].file, "https://hentaigif.org/content/gifs/s/hentai/21_min.gif") && !strcmp(p[0].ext, "gif") && !strcmp(p[0].page, "https://hentaigif.org/b-hat/"), "its answer: %d %s", n, n ? p[0].file : "");
    lv_posts_free(p, n);
    p = lv_booru_parse(s, "{\"html\":\"\"}", 11, LV_R_ALL, &n);
    CHECK(p && n == 0, "no more of them");
    lv_posts_free(p, n);
  }
  { // PornGifs: a GIF's number is all there is: those in the lists of the tags that are never shown are left out, read as far back as they go
    const LvSite *s = named("PornGifs");
    lv_booru_url(s, "", 15, LV_SORT_LATEST, 1, u, sizeof u); lv_booru_url(s, "", 15, LV_SORT_LATEST, 3, t, sizeof t);
    CHECK(s && !strcmp(u, "https://porngifs.com/ajax/scrolldown?loadcount=0&tag=hentai") && !strcmp(t, "https://porngifs.com/ajax/scrolldown?loadcount=40&tag=hentai"), "its pages: %s, %s", u, t);
    lv_booru_url(s, "hat", 15, LV_SORT_LATEST, 1, u, sizeof u);
    CHECK(!u[0], "no search: its other tags aren't drawn");
    const char *list = "[{\"id\":\"900\",\"title\":\"\",\"src\":\"900\"},{\"id\":\"850\",\"src\":\"850\"},{\"id\":\"800\",\"src\":\"800\"}]";
    int n = 0;
    LvPost *p = lv_booru_parse(s, list, strlen(list), LV_R_ALL, &n);
    CHECK(n == 3 && !strcmp(p[0].file, "https://cdn.porngifs.com/img/900") && !strncmp(p[0].preview, "https://cdn.porngifs.com/img/900#lv-part:", 41) && !strcmp(p[0].ext, "gif") && !strcmp(p[0].page, "https://porngifs.com/tag/hentai/900"), "%d", n);
    int k = 0;
    while (lv_list_asks(s, p, n, k, u, sizeof u)) k++;
    CHECK(k == 4 && lv_list_asks(s, p, n, 0, u, sizeof u) && !strcmp(u, "https://porngifs.com/ajax/scrolldown?loadcount=0&tag=schoolgirl"), "%d tags: %s", k, u);
    char full[2000] = "[";
    for (k = 0; k < 20; k++) sprintf(full + strlen(full), "%s{\"id\":\"%d\"}", k ? "," : "", 1000 - k * 5); // (1000 to 905: not as far back as the list yet)
    strcat(full, "]");
    CHECK(lv_list_hears(s, u, p, &n, full) == 0 && lv_list_asks(s, p, n, 0, u, sizeof u) && !strcmp(u, "https://porngifs.com/ajax/scrolldown?loadcount=20&tag=schoolgirl"), "further back: %s", u);
    CHECK(lv_list_hears(s, u, p, &n, "<html>") != 0 && lv_list_hears(s, u, p, &n, "{}") != 0, "an answer that isn't one");
    CHECK(lv_list_hears(s, u, p, &n, "[{\"id\":\"850\"},{\"id\":\"700\"}]") == 0, "the rest of it");
    CHECK(lv_list_asks(s, p, n, 0, u, sizeof u) && strstr(u, "loadcount=0&tag=student") && lv_list_hears(s, u, p, &n, "false") == 0, "none of that: %s", u);
    CHECK(lv_list_asks(s, p, n, 0, u, sizeof u) && strstr(u, "&tag=teen") && lv_list_hears(s, u, p, &n, "[{\"id\":\"800\"}]") == 0, "%s", u);
    CHECK(lv_list_asks(s, p, n, 0, u, sizeof u) && strstr(u, "&tag=young+and+old") && lv_list_hears(s, u, p, &n, "[]") == 0 && !lv_list_asks(s, p, n, 0, u, sizeof u), "%s", u);
    lv_list_sift(s, p, &n);
    CHECK(n == 1 && p[0].id == 900, "those in them are out: %d", n);
    lv_posts_free(p, n);
    p = lv_booru_parse(s, list, strlen(list), LV_R_ALL, &n);
    CHECK(!lv_list_asks(s, p, n, 0, u, sizeof u), "asked for again: %s", u);
    lv_list_sift(s, p, &n);
    CHECK(n == 1, "kept from before: %d", n);
    lv_posts_free(p, n);
    p = lv_booru_parse(s, "[{\"id\":\"950\"}]", 14, LV_R_ALL, &n);
    CHECK(n == 1 && lv_list_asks(s, p, n, 3, u, sizeof u) && !lv_list_asks(s, p, n, 4, u, sizeof u), "a newer one: from the start");
    lv_posts_free(p, n);
    p = lv_booru_parse(s, "false", 5, LV_R_ALL, &n);
    CHECK(p && n == 0, "no more of them");
    lv_posts_free(p, n);
  }
  // Rule34.xyz: a search that's sent; a list with each one's tags, what's never shown not in it; its page's looked through too
  const LvSite *x = named("Rule34.xyz");
  lv_booru_url(x, "big_hat loli -red", 15, LV_SORT_LATEST, 3, u, sizeof u);
  CHECK(!strcmp(u, "https://rule34.xyz/api/v2/post/search/root#lv-json:{\"includeTags\":[\"big hat\"],\"type\":1,\"take\":40,\"skip\":80,\"sortBy\":0,\"fullPosts\":true}"), "its search: %s", u);
  {
#define X34(id, tags) "{\"id\":" #id ",\"type\":1,\"width\":640,\"height\":360,\"files\":{\"12\":[2],\"100\":[2]},\"tags\":[" tags "]}"
    const char *l = "{\"items\":[" X34(1001, "{\"value\":\"Big Hat\",\"type\":1},{\"value\":\"heart-shaped pupils\",\"type\":1},{\"value\":\"best of the week\",\"type\":32}") ","
      X34(1002, "{\"value\":\"child bearing hips\",\"type\":1}") "," X34(1003, "{\"value\":\"teenage girl\",\"type\":1}") "," X34(1004, "{\"value\":\"schoolgirl uniform\",\"type\":1}") ","
      X34(1005, "{\"value\":\"aged down\",\"type\":1}") "," X34(1006, "{\"value\":\"child\",\"type\":1}") "," X34(1007, "{\"value\":\"school pupils\",\"type\":1}") "," X34(1008, "{\"value\":\"young female\",\"type\":1}") "," X34(1009, "") "]}";
    int n = 0;
    LvPost *p = lv_booru_parse(x, l, strlen(l), LV_R_ALL, &n);
    CHECK(n == 3 && p[0].id == 1001 && !strcmp(p[0].tags, "big_hat heart_shaped_pupils") && p[1].id == 1002 && p[2].id == 1009 && !p[2].tags[0], "a list's tags: %d [%s]", n, n ? p[0].tags : "");
    lv_posts_free(p, n);
  }
  clip_one("Rule34.xyz", "{\"items\":[{\"id\":1234567,\"type\":1,\"likes\":4,\"duration\":61,\"width\":1280,\"height\":720,\"files\":{\"10\":[2],\"12\":[2],\"14\":[2],\"100\":[2],\"102\":[2]}},{\"id\":5,\"type\":0,\"files\":{\"10\":[2]}}],\"cursor\":\"x\"}",
           1, "https://rule34.xyz/post/1234567", "https://rule34.xyz/post/1234567", "", "mp4");
  CHECK(!strcmp(lv_page_ask("https://rule34.xyz/post/1234567", u, sizeof u), "https://rule34.xyz/api/v2/post/1234567") && !strcmp(lv_page_ask("https://a.test/post/1", t, sizeof t), "https://a.test/post/1"), "what's read of it: %s", u);
  const char *post = "{\"id\":1234567,\"files\":{\"100\":[2],\"112\":[2],\"113\":[2]},\"tags\":[{\"value\":\"big hat\",\"type\":1},{\"value\":\"best of the week\",\"type\":32}]}";
  CHECK(!lv_page_video(BK_R34X, post, u, sizeof u, &nev, 0) && !strcmp(u, "https://rule34xyz.b-cdn.net/posts/1234/1234567/1234567.mov720.mp4"), "its video: %s", u);
  CHECK(!lv_page_video(BK_R34X, post, u, sizeof u, &nev, 1) && strstr(u, ".mov480.mp4") && !lv_page_tags(BK_R34X, post, t, sizeof t) && !strcmp(t, "big_hat"), "a small one: %s [%s]", u, t);
  CHECK(lv_page_video(BK_R34X, "{\"id\":7,\"files\":{\"100\":[0]},\"tags\":[{\"value\":\"loli\",\"type\":1}]}", u, sizeof u, &nev, 0) && nev == 1 && !u[0], "never: %d %s", nev, u);
  CHECK(lv_page_video(BK_R34X, "{\"id\":7,\"files\":{\"100\":[0]},\"tags\":[{\"value\":\"aged down\",\"type\":1}]}", u, sizeof u, &nev, 0) && nev == 1, "never, in two words: %d", nev);
  CHECK(!lv_page_video(BK_R34X, "{\"id\":7001,\"files\":{\"100\":[0]},\"tags\":[]}", u, sizeof u, &nev, 0) && !nev && !strcmp(u, "https://rule34.xyz/posts/7/7001/7001.mov.mp4"), "one that isn't on its CDN: %s", u);
  // Redgifs: its token; only what's tagged as hentai
  const char *tok = "{\"token\":\"abcdefghijklmnopqrstuvwxyz\",\"addr\":\"x\"}";
  CHECK(!lv_rgifs_token(tok, strlen(tok), t, sizeof t) && !strcmp(t, "abcdefghijklmnopqrstuvwxyz") && lv_rgifs_token("{\"error\":1}", 11, t, sizeof t), "its token");
  lv_booru_url(named("Redgifs"), "big_hat maid", 15, LV_SORT_HOT, 2, u, sizeof u);
  CHECK(!strcmp(u, "https://api.redgifs.com/v2/gifs/search?tags=Hentai%2CBig+Hat%2CMaid&order=trending&count=40&page=2"), "its search: %s", u);
#define RG(id, tag) "{\"id\":\"" id "\",\"type\":1,\"duration\":12.6,\"width\":1920,\"height\":1080,\"likes\":3,\"tags\":[" tag "],\"urls\":{\"sd\":\"https://media.redgifs.com/" id "-mobile.mp4\",\"hd\":\"https://media.redgifs.com/" id ".mp4\",\"poster\":\"https://media.redgifs.com/" id "-poster.jpg\",\"thumbnail\":\"https://media.redgifs.com/" id "-mobile.jpg\"}}"
  clip_one("Redgifs", "{\"gifs\":[" RG("one", "\"Hentai\",\"Big Hat\"") "," RG("two", "\"Amateur\"") "," RG("three", "\"Hentai\",\"Teen\"") "],\"page\":1}",
           1, "https://media.redgifs.com/one-mobile.mp4", "https://www.redgifs.com/watch/one", "big_hat", "mp4");
  clip_one("Redgifs", "{\"gifs\":null,\"page\":9}", 0, "", "", "", "");
  // Eporner: names and keywords in its list, its files on its page
  clip_one("Eporner", "{\"videos\":[{\"id\":\"q1\",\"title\":\"Blue hat episode 2\",\"keywords\":\"hentai, hat\",\"url\":\"https://www.eporner.com/video-q1/blue-hat/\",\"length_sec\":\"982\",\"default_thumb\":{\"src\":\"https://static.eporner.com/1.jpg\"}},"
           "{\"id\":\"q2\",\"title\":\"Something else\",\"keywords\":\"outdoors\",\"url\":\"https://www.eporner.com/video-q2/x/\",\"length_sec\":\"100\",\"default_thumb\":{\"src\":\"https://static.eporner.com/2.jpg\"}}]}",
           1, "https://www.eporner.com/video-q1/blue-hat/", "https://www.eporner.com/video-q1/blue-hat/", "blue hat episode 2", "mp4");
  const char *ep = "\"keywords\": \"hentai, hat\"}<a href=\"/dload/q1/240/9-240p.mp4\">a</a><a href=\"/dload/q1/480/9-480p.mp4\">a</a><a href=\"/dload/q1/720/9-720p-av1.mp4\">a</a><a href=\"/dload/q1/720/9-720p.mp4\">a</a><a href=\"/dload/q1/1080/9-1080p.mp4\">a</a>";
  CHECK(!lv_page_video(BK_EPORN, ep, u, sizeof u, &nev, 0) && !strcmp(u, "https://www.eporner.com/dload/q1/720/9-720p.mp4"), "its video: %s", u);
  CHECK(!lv_page_video(BK_EPORN, ep, u, sizeof u, &nev, 1) && strstr(u, "/240/"), "a small one: %s", u);
  static const char *const LASTS[][2] = {{"PT2H57M45S", "/480/"}, {"PT1H", "/480/"}, {"PT45M10S", "/480/"}, {"PT0H20M3S", "/720/"}, {"PT58S", "/720/"}, {"", "/720/"}}; // (a whole film: not the sharpest)
  for (int k = 0; k < 6; k++) {
    char pg[600];
    snprintf(pg, sizeof pg, "\"duration\": \"%s\",\"keywords\":\"one\"}<a href=\"/dload/q/720/1-720p.mp4\"><a href=\"/dload/q/480/1-480p-av1.mp4\"><a href=\"/dload/q/480/1-480p.mp4\"><a href=\"/dload/q/360/1-360p.mp4\">", LASTS[k][0]);
    CHECK(!lv_page_video(BK_EPORN, pg, u, sizeof u, &nev, 0) && strstr(u, LASTS[k][1]) && !strstr(u, "av1"), "%s long: %s", LASTS[k][0], u);
  }
  CHECK(lv_page_video(BK_EPORN, "\"keywords\":\"hentai, schoolgirl\"}<a href=\"/dload/q1/480/9-480p.mp4\">", u, sizeof u, &nev, 0) && nev == 1, "never: %d", nev);
  // ThatPervert counts from its oldest page
  int n = 0;
  LvPost *p = lv_booru_parse(named("ThatPervert"), "<div class=\"pagination_expanded\"><span class='current'>295</span><a href='/tag/x/all/294'>294</a>", 96, 15, &n);
  lv_posts_free(p, n);
  lv_booru_url(named("ThatPervert"), "", 15, 0, 2, u, sizeof u);
  CHECK(!strcmp(u, "https://thatpervert.com/tag/hentai+gifs/all/294"), "its second page: %s", u);
  lv_booru_url(named("ThatPervert"), "hat", 15, 0, 1, u, sizeof u);
  CHECK(!u[0], "no search where there's none: %s", u);
}
int main(void) {
  // every built-in site counted: one added to the list but not to the count was never offered
  CHECK(LV_NSITES == LV_NBUILTIN && LV_SITES[LV_NBUILTIN - 1].name && LV_SITES[LV_NBUILTIN].name == NULL, "built-in count %d", LV_NBUILTIN);
  CHECK(site("HentaiOcean") != NULL, "HentaiOcean listed");
  { // what a video's size is called: from 1080p up, lying or upright, one cut a little smaller too; nothing for a picture, or a size that's made up
    static const struct { int w, h; const char *is; } R[] = {
      {1920, 1080, "1080p"}, {1080, 1920, "1080p"}, {1920, 800, "1080p"}, {1080, 1080, "1080p"}, {1440, 1080, "1080p"}, {1888, 1062, "1080p"}, {1920, 1088, "1080p"}, {2048, 1152, "1080p"},
      {2560, 1440, "1440p"}, {1440, 2560, "1440p"}, {2560, 1080, "1440p"}, {3840, 2160, "4K"}, {2160, 3840, "4K"}, {3840, 1600, "4K"}, {4096, 2160, "4K"},
      {1280, 720, NULL}, {720, 1280, NULL}, {1600, 900, NULL}, {1280, 1024, NULL}, {608, 1080, NULL}, {0, 0, NULL}, {1920, 0, NULL}};
    for (unsigned k = 0; k < sizeof R / sizeof *R; k++) for (int own = 0; own < 2; own++) {
      LvPost p = {.width = own ? 1920 : R[k].w, .height = own ? 1080 : R[k].h, .guess = own, .own_w = (short)(own ? R[k].w : 0), .own_h = (short)(own ? R[k].h : 0), .ext = "mp4"};
      const char *is = lv_post_res(&p);
      CHECK(R[k].is ? is && !strcmp(is, R[k].is) : !is, "%d x %d%s: %s", R[k].w, R[k].h, own ? ", as the video says" : "", is ? is : "nothing");
      strcpy(p.ext, "webm"); CHECK(lv_post_res(&p) == is, "%d x %d webm", R[k].w, R[k].h);
      strcpy(p.ext, "gif"); CHECK(!lv_post_res(&p), "a GIF of %d x %d", R[k].w, R[k].h);
    }
    LvPost none = {.own_w = 1920, .own_h = 1080, .ext = "mp4"}; // (a board that says no size at all)
    CHECK(lv_post_res(&none) && !strcmp(lv_post_res(&none), "1080p"), "its size came from the video only");
  }
  // HentaiCity: eight minutes and longer, its counter links undone, each episode's tags and MP4
  {
    LvSite hy = {"HentaiCity", BK_HCITY, "https://www.hentaicity.com", NULL, 1, 0, NULL, NULL, NULL, 1};
    char u[600];
    lv_booru_url_ex(&hy, "", LV_R_ALL, LV_SORT_HOT, 0, NULL, 2, u, sizeof u);
    CHECK(!strcmp(u, "https://www.hentaicity.com/videos/straight/all-popular-2.html?min_duration=480"), "hcity url %s", u);
    size_t n;
    char *t = slurp("tests/booru/hcity_list.html", &n);
    int c = 0;
    LvPost *p = lv_booru_parse(&hy, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 20, "hcity cards %d", c);
    for (int k = 0; p && k < c; k++) CHECK(!strncmp(p[k].page, "https://www.hentaicity.com/video/", 33) && !strstr(p[k].page, "click") && strstr(p[k].preview, "main.jpg") && p[k].duration >= 480, "hcity card %d %s %d", k, p[k].page, p[k].duration);
    CHECK(clips(p, c, "/trailer.mp4?nvb=") == c, "hcity: %d clips for %d cards", clips(p, c, "/trailer.mp4?nvb="), c);
    lv_posts_free(p, c);
    free(t);
    t = slurp("tests/booru/hcity_episode.html", &n);
    LvPost q = {0};
    q.file = strdup("x");
    CHECK(lv_item_check(&hy, &q, t) == 1 && !strcmp(q.file, "https://www.hentaicity.com/flv/0807/38331/720p.mp4"), "hcity mp4 %s", q.file);
    char fb[600];
    CHECK(lv_video_fallback(q.file, fb, sizeof fb) == 0 && !strcmp(fb, "https://www.hentaicity.com/flv/0807/38331/480p.mp4"), "hcity fallback %s", fb);
    CHECK(lv_video_fallback("https://www.hentaicity.com/flv/0807/38331/480p.mp4", fb, sizeof fb) == 0 && !strcmp(fb, "https://www.hentaicity.com/flv/0807/38331/mobile.mp4"), "hcity fallback %s", fb);
    char *bad = malloc(n + 100);
    snprintf(bad, n + 100, "<a href=\"https://www.hentaicity.com/tags/video/loli\">x</a>%s", t);
    CHECK(lv_item_check(&hy, &q, bad) == 0, "hcity never-shown tag");
    free(bad); free(q.file); free(t);
  }
  // the episode sites: HentaiWorld and HentaiCloud (their lists, then each episode's page)
  {
    LvSite hw = {"HentaiWorld", BK_HWORLD, "https://hentaiworld.tv", NULL, 1, 0, NULL, NULL, NULL, 1};
    LvSite hc = {"HentaiCloud", BK_HCLOUD, "https://www.hentaicloud.com", NULL, 1, 0, NULL, NULL, NULL, 1};
    CHECK(lv_site_checks_items(&hw) && lv_site_checks_items(&hc) && !lv_site_is_booru(&hw), "episode sites check each item");
    char u[600];
    lv_booru_url_ex(&hw, "", LV_R_ALL, LV_SORT_HOT, 0, NULL, 2, u, sizeof u);
    CHECK(!strcmp(u, "https://hentaiworld.tv/trending?page=2"), "hw url %s", u);
    lv_booru_url_ex(&hc, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 3, u, sizeof u);
    CHECK(!strcmp(u, "https://www.hentaicloud.com/videos?o=mr&page=3"), "hc url %s", u);
    size_t n;
    { // the sites whose lists are cards: a link, its picture, its name, its length
      const LvSite *cs = NULL;
      int eps = 0;
      for (int k = 0; k < LV_NBUILTIN; k++) if (LV_SITES[k].kind == BK_CARDS) {
        char a[600], b[600], c[600];
        lv_booru_url(&LV_SITES[k], "", 15, 0, 1, a, sizeof a); lv_booru_url(&LV_SITES[k], "", 15, 0, 3, b, sizeof b); lv_booru_url(&LV_SITES[k], "amber_lake", 15, 0, 3, c, sizeof c);
        const int page = !strstr(c, "/hentai/amber-lake"); // (Hentaverse: a show's asked for by its own page, and that's all of it)
        CHECK(!strncmp(a, LV_SITES[k].base, strlen(LV_SITES[k].base)) && strcmp(a, b) && strstr(b, "3") && (strstr(c, "3") || !page) && strstr(c, "amber") && !strstr(c, "_"), "%s: %s, %s, %s", LV_SITES[k].name, a, b, c);
        eps += lv_site_episodes(&LV_SITES[k]);
        if (!strcmp(LV_SITES[k].name, "Rule34s")) cs = &LV_SITES[k];
      }
      CHECK(cs && eps == 8 && !lv_site_episodes(cs), "%d of the card sites have episodes", eps);
      size_t cn; int c = 0;
      char *ct = slurp("tests/booru/cards_list.html", &cn);
      LvPost *cp = lv_booru_parse(cs, ct, cn, LV_R_ALL, &c);
      CHECK(cp && c == 2, "cards: %d", c); // (once each; one refused by its name, one without a picture, an advert)
      if (c == 2) {
        CHECK(!strcmp(cp[0].page, "https://rule34s.com/watch/amber-lake-walk-1201") && !strcmp(cp[0].preview, "https://cdn.example.net/t/1201%20a.jpg") && cp[0].duration == 65 && strstr(cp[0].tags, "amber lake"), "card 1: %s %s %d", cp[0].page, cp[0].preview, cp[0].duration);
        CHECK(!strcmp(cp[1].page, "https://rule34s.com/watch/copper-sky-dance-1202") && cp[1].duration == 3723 && !strstr(cp[1].tags, "thumbnail"), "card 2: %s %d [%s]", cp[1].page, cp[1].duration, cp[1].tags);
      }
      lv_posts_free(cp, c); free(ct);
      ct = slurp("tests/booru/cards_page.html", &cn);
      LvPost q = {.tags = strdup("x")};
      CHECK(lv_item_check(cs, &q, ct) == 1 && q.file && !strcmp(q.file, "https://cdn.example.net/v/1201-720.mp4?a=1&b=2"), "card page: %s", q.file ? q.file : "none");
      char *tag = strstr(ct, ">walk<");
      if (tag) memcpy(tag + 1, "teen", 4);
      CHECK(tag && lv_item_check(cs, &q, ct) == 0, "card page: its tags aren't looked at");
      free(q.tags); free(q.file); free(ct);
      // (several sizes of it: the one the Vita plays best, whatever their order)
      static const struct { const char *in, *want; } SZ[] = {
        {"<source src='https://c.test/a.mp4' size='1080'><source src='https://c.test/b.mp4' size='480'><source src='https://c.test/c.mp4' size='360'>", "https://c.test/b.mp4"},
        {"<source src='https://c.test/a.mp4' label='1080p'><source src='https://c.test/b.mp4' label='720p'><source src='https://c.test/c.mp4' label='480p'>", "https://c.test/b.mp4"},
        {"<source src='https://c.test/17205.mp4'><source src='https://c.test/x_1280x720.mp4'>", "https://c.test/x_1280x720.mp4"},
        {"<source src='https://c.test/a.mp4' size='360'><source src='https://c.test/b.mp4' size='1080'>", "https://c.test/b.mp4"},
        {"<source src='https://c.test/a.mp4'><source src='https://c.test/b.mp4'>", "https://c.test/a.mp4"},
      };
      for (int k = 0; k < (int)(sizeof SZ / sizeof *SZ); k++) {
        char html[700]; size_t hn = 0;
        for (const char *x = SZ[k].in; *x; x++) html[hn++] = *x == '\'' ? '"' : *x;
        html[hn] = 0;
        LvPost s = {.tags = strdup("x")};
        CHECK(lv_item_check(cs, &s, html) == 1 && s.file && !strcmp(s.file, SZ[k].want), "of several sizes (%d): %s", k, s.file ? s.file : "none");
        free(s.tags); free(s.file);
      }
    }
    clip_sites_test();
  pic_sites_test();
    char *t = slurp("tests/booru/hworld_list.html", &n);
    int c = 0;
    LvPost *p = lv_booru_parse(&hw, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 20, "hw cards %d", c);
    for (int k = 0; p && k < c; k++) CHECK(strstr(p[k].preview, "cover-268.webp") && p[k].mid && strstr(p[k].mid, "cover-536.webp") && !strncmp(p[k].page, "https://hentaiworld.tv/videos/", 30) && p[k].duration > 60 && lv_is_long(&hw, &p[k]), "hw card %d %s %d", k, p[k].preview, p[k].duration);
    CHECK(clips(p, c, "https://cdn.hentaiworld.tv/videos/") == c, "hw: %d clips for %d cards", clips(p, c, "https://cdn.hentaiworld.tv/videos/"), c);
    lv_posts_free(p, c);
    free(t);
    t = slurp("tests/booru/hworld_episode.html", &n);
    LvPost q = {0};
    q.file = strdup("x");
    CHECK(lv_item_check(&hw, &q, t) == 1 && strstr(q.file, "cdn.hentaiworld.tv/") && strstr(q.file, "video.mp4"), "hw episode mp4 %s", q.file);
    free(q.file);
    // (a tag of the never-shown words, in the page's data: not shown)
    {
      const char *tl = strstr(t, "tags:$R[");
      CHECK(tl != NULL, "hw episode has its tags");
      if (tl) {
        char *bad = malloc(n + 100);
        snprintf(bad, n + 100, "%.*s{name:\"Loli\",slug:\"x\"},%s", (int)(strchr(tl, '=') + 2 - t), t, strchr(tl, '=') + 2);
        q.file = strdup("x");
        CHECK(lv_item_check(&hw, &q, bad) == 0, "hw never-shown tag");
        free(q.file); free(bad);
      }
    }
    free(t);
    // Hentai Moon (KVS, its own list pages): its cards, and its video page's 480p MP4
    {
      LvSite hm = {"Hentai Moon", BK_HMOON, "https://hentai-moon.com", NULL, 1, 0, NULL, NULL, NULL, 1};
      char mu[600];
      lv_booru_url_ex(&hm, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, mu, sizeof mu);
      CHECK(!strcmp(mu, "https://hentai-moon.com/latest-updates/2/"), "hm url %s", mu);
      lv_booru_url_ex(&hm, "big_breasts", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, mu, sizeof mu);
      CHECK(strstr(mu, "/search/big-breasts/") && strstr(mu, "q=big+breasts"), "hm search %s", mu);
      char *mt = slurp("tests/booru/hmoon_list.html", &n);
      int mc = 0;
      LvPost *mp = lv_booru_parse(&hm, mt, n, LV_R_ALL, &mc);
      CHECK(mp && mc >= 15, "hm cards %d", mc);
      for (int k = 0; mp && k < mc; k++) CHECK(mp[k].id > 0 && strstr(mp[k].page, "/videos/") && strstr(mp[k].preview, "videos_screenshots") && mp[k].mid && strstr(mp[k].mid, "/preview.jpg") && !strstr(mp[k].mid, "320x181") && mp[k].duration > 60 && lv_is_long(&hm, &mp[k]), "hm card %d", k);
      lv_posts_free(mp, mc);
      free(mt);
      mt = slurp("tests/booru/hmoon_video.html", &n);
      char mp4[1024]; int nev = 0;
      CHECK(lv_kvs_video(mt, mp4, sizeof mp4, &nev) == 0 && strstr(mp4, "/get_file/") && strstr(mp4, "_720p.mp4") && !nev, "hm mp4 %s", mp4);
      free(mt);
    }
    // (an address that was taken gets a digit more: the title says which episode it is)
    {
      static const struct { const char *page, *tags, *name; } N[] = {
        {"https://x.test/videos/29/copper-sky-ep-11/", "copper sky   ep 1", "Copper sky ep 1"}, {"https://x.test/videos/29/copper-sky-the-view1/", "copper sky  the view", "Copper sky the view"},
        {"https://x.test/videos/29/copper-sky-ep-11/", "copper sky   ep 11", "Copper sky ep 11"}, {"https://x.test/videos/29/copper-sky-2/", "copper sky", "Copper sky 2"},
        {"https://x.test/videos/29/copper-sky-ep-1/", "copper sky   ep 1", "Copper sky ep 1"}, {"https://x.test/videos/29/copper-sky-ep-1/", "", "Copper sky ep 1"},
      };
      for (int k = 0; k < (int)(sizeof N / sizeof *N); k++) {
        char nm[100]; LvPost q = {.page = (char *)N[k].page, .tags = (char *)N[k].tags};
        lv_post_name(&q, nm, sizeof nm);
        CHECK(!strcmp(nm, N[k].name), "name %d: \"%s\"", k, nm);
      }
    }
    // A page that checks the browser, sent as if all were well: not an answer
    CHECK(lv_page_asks("\n<!DOCTYPE html><html><head><title>One moment, please...</title>") && lv_page_asks("<html><title> Just a moment...</title>"), "a browser check");
    CHECK(!lv_page_asks(NULL) && !lv_page_asks("") && !lv_page_asks("[{\"t\":\"<title>Just a moment\"}]") && !lv_page_asks("<html><title>Copper Sky</title><p>Just a moment") && !lv_page_asks("<html>"), "a page of its own");
    // Hentaigasm: its posts (the sidebar's repeats left out); an episode's file, spaces encoded
    {
      LvSite hg = {"Hentaigasm", BK_HGASM, "https://hentaigasm.com", NULL, 0, 0, NULL, NULL, NULL, 1};
      char gu[600];
      lv_booru_url_ex(&hg, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 3, gu, sizeof gu);
      CHECK(!strcmp(gu, "https://hentaigasm.com/page/3/"), "hg url %s", gu);
      lv_booru_url_ex(&hg, "elf", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, gu, sizeof gu);
      CHECK(!gu[0], "hg search: one page");
      char *gt = slurp("tests/booru/hgasm_list.html", &n);
      int gc = 0;
      LvPost *gp = lv_booru_parse(&hg, gt, n, LV_R_ALL, &gc);
      CHECK(gp && gc >= 20, "hg cards %d", gc);
      for (int k = 0; gp && k < gc; k++) {
        CHECK(!strchr(gp[k].preview, ' ') && !strncmp(gp[k].page, "https://hentaigasm.com/", 23) && lv_site_checks_items(&hg), "hg card %d %s", k, gp[k].preview);
        for (int j = 0; j < k; j++) CHECK(gp[j].id != gp[k].id, "hg card %d repeated", k);
      }
      lv_posts_free(gp, gc);
      free(gt);
      gt = slurp("tests/booru/hgasm_episode.html", &n);
      LvPost gq = {0};
      gq.file = strdup("x");
      CHECK(lv_item_check(&hg, &gq, gt) == 1 && !strncmp(gq.file, "https://", 8) && strstr(gq.file, ".mp4") && !strchr(gq.file, ' '), "hg file %s", gq.file);
      free(gq.file);
      free(gt);
    }
    // HentaiMama: its episodes; a page's players' number, the MP4 player, its 480p file
    {
      LvSite hm = {"HentaiMama", BK_HMAMA, "https://hentaimama.io", NULL, 0, 0, NULL, NULL, NULL, 1};
      char hu[600];
      lv_booru_url_ex(&hm, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, hu, sizeof hu);
      CHECK(!strcmp(hu, "https://hentaimama.io/episodes/page/2/"), "hmama url %s", hu);
      lv_booru_url_ex(&hm, "elf", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, hu, sizeof hu);
      CHECK(!hu[0], "hmama: no search");
      char *ht = slurp("tests/booru/hmama_list.html", &n);
      int hc = 0;
      LvPost *hp = lv_booru_parse(&hm, ht, n, LV_R_ALL, &hc);
      CHECK(hp && hc >= 20, "hmama cards %d", hc);
      for (int k = 0; hp && k < hc; k++)
        CHECK(hp[k].id > 0 && !strncmp(hp[k].page, "https://hentaimama.io/episodes/", 31) && !strncmp(hp[k].preview, "https://", 8) && lv_post_is_video(&hp[k]), "hmama card %d", k);
      lv_posts_free(hp, hc);
      free(ht);
      ht = slurp("tests/booru/hmama_episode.html", &n);
      char id[24];
      CHECK(lv_hmama_post(ht, id, sizeof id) == 0 && !strcmp(id, "84626"), "hmama post %s", id);
      LvPost hq = {0};
      hq.file = strdup("x");
      CHECK(lv_item_check(&hm, &hq, ht) == 1, "hmama check");
      free(hq.file);
      free(ht);
      ht = slurp("tests/booru/hmama_players.json", &n);
      char eu[1000];
      CHECK(lv_hmama_embed(ht, eu, sizeof eu) == 0 && strstr(eu, "dt_embed=hls-mp4&p=") && !strchr(eu, '\\'), "hmama embed %s", eu);
      free(ht);
      ht = slurp("tests/booru/hmama_player.html", &n);
      CHECK(lv_hmama_file(ht, eu, sizeof eu) == 0 && strstr(eu, "720p") && !strncmp(eu, "https://", 8) && !strchr(eu, '\\'), "hmama file %s", eu);
      free(ht);
    }
    // MioHentai: its posts as JSON (a search, Random further along); an episode's MP4
    {
      LvSite mh = {"MioHentai", BK_MIO, "https://miohentai.com", NULL, 0, 0, NULL, NULL, NULL, 1};
      char mu[600];
      lv_booru_url_ex(&mh, "big_boobs", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, mu, sizeof mu);
      CHECK(strstr(mu, "/wp-json/wp/v2/posts?per_page=24&page=2&search=big+boobs&"), "mio url %s", mu);
      char *mt = slurp("tests/booru/mio_list.json", &n);
      int mc = 0;
      LvPost *mp = lv_booru_parse(&mh, mt, n, LV_R_ALL, &mc);
      CHECK(mp && mc >= 20, "mio cards %d", mc);
      for (int k = 0; mp && k < mc; k++)
        CHECK(mp[k].id > 0 && !strncmp(mp[k].page, "https://miohentai.com/", 22) && !strncmp(mp[k].preview, "https://", 8) && mp[k].tags[0], "mio card %d", k);
      CHECK(mp && strstr(mp[0].tags, "creampie"), "mio tags %s", mp ? mp[0].tags : "");
      lv_posts_free(mp, mc);
      free(mt);
      mt = slurp("tests/booru/mio_episode.html", &n);
      LvPost mq = {0};
      mq.file = strdup("x"); mq.tags = strdup("big boobs");
      CHECK(lv_item_check(&mh, &mq, mt) == 1 && !strncmp(mq.file, "https://cdn.miohentai.com/index.php?data=", 41), "mio file %s", mq.file);
      free(mq.file); free(mq.tags);
      free(mt);
    }
    // 4chan: a board's catalog, 40 pictures a page, the words searched in a thread's subject or text
    {
      LvSite fc = {"4chan /h/", BK_4CHAN, "https://a.4cdn.org/h", "https://boards.4chan.org/h", 0, 0, NULL, NULL, NULL, 0};
      char fu[600];
      lv_booru_url_ex(&fc, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, fu, sizeof fu);
      CHECK(!strcmp(fu, "https://a.4cdn.org/h/catalog.json"), "4chan url %s", fu);
      char *ft = slurp("tests/booru/fourchan_catalog.json", &n);
      int fn = 0;
      LvPost *fp = lv_booru_parse(&fc, ft, n, LV_R_ALL, &fn);
      CHECK(fp && fn == 40, "4chan page 1: %d", fn);
      for (int k = 0; fp && k < fn; k++) CHECK(!strncmp(fp[k].file, "https://i.4cdn.org/h/", 21) && strstr(fp[k].preview, "s.jpg") && strstr(fp[k].page, "/thread/") && fp[k].width > 0, "4chan post %d", k);
      long long first = fn ? fp[0].id : 0;
      lv_posts_free(fp, fn);
      lv_booru_url_ex(&fc, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, fu, sizeof fu);
      fp = lv_booru_parse(&fc, ft, n, LV_R_ALL, &fn);
      CHECK(fp && fn > 0 && fp[0].id != first, "4chan page 2: %d", fn);
      lv_posts_free(fp, fn);
      lv_booru_url_ex(&fc, "", LV_R_GENERAL, LV_SORT_LATEST, 0, NULL, 1, fu, sizeof fu);
      CHECK(!fu[0], "4chan: nothing for all ages");
      free(ft);
    }
    // booru.org: its HTML list, tags and rating in each thumbnail's title; the picture on the post's page
    {
      LvSite bo = {"All Girl", BK_BOORUORG, "https://allgirl.booru.org", NULL, 0, 0, NULL, NULL, NULL, 0};
      char bu[600];
      lv_booru_url_ex(&bo, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 3, bu, sizeof bu);
      CHECK(!strcmp(bu, "https://allgirl.booru.org/index.php?page=post&s=list&tags=all&pid=40"), "bo url %s", bu);
      char *bt = slurp("tests/booru/booruorg_list.html", &n);
      int bn = 0;
      LvPost *bp = lv_booru_parse(&bo, bt, n, LV_R_ALL, &bn);
      CHECK(bp && bn == 20 && lv_site_checks_items(&bo), "bo posts %d", bn);
      for (int k = 0; bp && k < bn; k++) CHECK(strstr(bp[k].preview, "thumbs.booru.org") && strstr(bp[k].page, "s=view&id=") && bp[k].tags[0] && bp[k].tags[strlen(bp[k].tags) - 1] != ' ', "bo post %d", k);
      char *bv = slurp("tests/booru/booruorg_view.html", &n);
      CHECK(bp && bn && lv_item_check(&bo, &bp[0], bv) == 1 && strstr(bp[0].file, "img.booru.org/") && !strcmp(bp[0].file, bp[0].sample), "bo picture %s", bn ? bp[0].file : "");
      lv_posts_free(bp, bn);
      free(bv);
      free(bt);
    }
    // HentaiOcean: its feed, 24 a page, a search over its titles; an episode's page naming its file
    {
      LvSite ho = {"HentaiOcean", BK_HOCEAN, "https://hentaiocean.com", NULL, 0, 0, NULL, NULL, NULL, 1};
      char hu[400];
      lv_booru_url_ex(&ho, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, hu, sizeof hu);
      CHECK(!strcmp(hu, "https://hentaiocean.com/rss.xml"), "ho url %s", hu);
      char *rt = slurp("tests/booru/hocean_rss.xml", &n);
      int hc2 = 0;
      LvPost *hp = lv_booru_parse(&ho, rt, n, LV_R_ALL, &hc2);
      CHECK(hp && hc2 == 24 && !strncmp(hp[0].page, "https://hentaiocean.com/watch/", 30) && strstr(hp[0].preview, "/assets/cover/"), "ho feed %d", hc2);
      lv_posts_free(hp, hc2);
      lv_booru_url_ex(&ho, "showtime", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, hu, sizeof hu);
      hp = lv_booru_parse(&ho, rt, n, LV_R_ALL, &hc2);
      CHECK(hp && hc2 >= 1 && strcasestr(hp[0].tags, "showtime"), "ho search %d", hc2);
      lv_posts_free(hp, hc2);
      free(rt);
      rt = slurp("tests/booru/hocean_watch.html", &n);
      LvPost hq = {0};
      hq.file = strdup("x");
      CHECK(lv_item_check(&ho, &hq, rt) == 1 && !strcmp(hq.file, "https://w2.hentaiocean.com/video/%5BHentaiOcean.com%5D%20Hitori%20Tsuma%2001.mp4"), "ho file %s", hq.file);
      free(hq.file);
      free(rt);
    }
    t = slurp("tests/booru/hcloud_list.html", &n);
    p = lv_booru_parse(&hc, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 20, "hc cards %d", c);
    for (int k = 0; p && k < c; k++) CHECK(strstr(p[k].file, "/media/videos/hd/") && strstr(p[k].preview, "/media/videos/tmb/") && p[k].duration >= 60, "hc card %d %s %d", k, p[k].file, p[k].duration);
    lv_posts_free(p, c);
    free(t);
    t = slurp("tests/booru/hcloud_episode.html", &n);
    q.file = strdup("keep");
    CHECK(lv_item_check(&hc, &q, t) == 1 && !strcmp(q.file, "keep"), "hc episode ok");
    // (a category of the never-shown words: not shown)
    char *bad = malloc(n + 200);
    const char *cat = strstr(t, "class=\"category\"");
    snprintf(bad, n + 200, "%.*s<a href=\"/videos/x\">Loli</a>%s", (int)(strstr(cat, "<ul>") + 4 - t), t, strstr(cat, "<ul>") + 4);
    CHECK(lv_item_check(&hc, &q, bad) == 0, "hc never-shown category");
    free(bad); free(q.file); free(t);
  }
  // AI-made: by tag (the boorus) or by title (the video sites)
  CHECK(lv_ai_made("1girl ai-generated solo") && lv_ai_made("cum by snu snu island ai generated") && lv_ai_made("x stable diffusion y"), "ai tags and titles");
  CHECK(!lv_ai_made("1girl aiko solo") && !lv_ai_made("air guitar") && !lv_ai_made("ai"), "not ai: other words");
  { // (what's left out is counted, so a page of nothing else isn't taken for an empty one; AI-made ones only go when that's switched on)
    const LvSite db = {"Danbooru", BK_DANBOORU, "https://danbooru.donmai.us", NULL, 1, 0, NULL, NULL, NULL, 0};
#define POST(id, tags, rating) "{\"id\":" id ",\"rating\":\"" rating "\",\"file_ext\":\"jpg\",\"image_width\":800,\"image_height\":600,\"tag_string\":\"" tags "\",\"file_url\":\"https://cdn.donmai.us/o/" id ".jpg\",\"large_file_url\":\"https://cdn.donmai.us/l/" id ".jpg\",\"preview_file_url\":\"https://cdn.donmai.us/p/" id ".jpg\"}"
    static const struct { const char *is, *t; int ai, ratings, here, out; } P[] = {
      {"never shown", "[" POST("1", "loli lake", "g") "," POST("2", "shota", "g") "]", 0, LV_R_ALL, 0, 2},
      {"never shown, AI-made or not", "[" POST("1", "loli ai-generated", "g") "]", 0, LV_R_ALL, 0, 1},
      {"another rating", "[" POST("3", "lake", "e") "]", 0, LV_R_GENERAL, 0, 1},
      {"AI-made, shown", "[" POST("4", "lake ai-generated", "g") "]", 0, LV_R_ALL, 1, 0},
      {"AI-made, hidden", "[" POST("4", "lake ai-generated", "g") "," POST("5", "lake", "g") "]", 1, LV_R_ALL, 1, 1},
      {"an empty page", "[]", 0, LV_R_ALL, 0, 0}};
#undef POST
    for (int k = 0; k < (int)(sizeof P / sizeof *P); k++) {
      int m = -1;
      lv_hide_ai(P[k].ai);
      const unsigned was = lv_left_out();
      LvPost *q = lv_booru_parse(&db, P[k].t, strlen(P[k].t), P[k].ratings, &m);
      CHECK(q && m == P[k].here && lv_left_out() - was == (unsigned)P[k].out, "%s: %d here, %u left out", P[k].is, m, lv_left_out() - was);
      lv_posts_free(q, m);
    }
    lv_hide_ai(0);
  }
  // xvideos (its hentai, ten minutes and longer): the search page and a video page
  {
    LvSite xv = {"XVideos Hentai", BK_XV, "https://www.xvideos.com", NULL, 1, 0, NULL, NULL, "hentai", 1};
    char u[600];
    lv_booru_url_ex(&xv, "succubus", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, u, sizeof u);
    CHECK(!strcmp(u, "https://www.xvideos.com/?k=hentai+succubus&durf=10min_more&sort=uploaddate&p=1"), "xv url %s", u);
    size_t n;
    char *t = slurp("tests/booru/xv_list.html", &n);
    int c = 0;
    LvPost *p = lv_booru_parse(&xv, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 15, "xv cards %d", c);
    int longs = 0;
    for (int k = 0; p && k < c; k++) {
      CHECK(!strncmp(p[k].page, "https://www.xvideos.com/video.", 30) && strstr(p[k].preview, ".jpg") && lv_post_is_video(&p[k]), "xv card %d %s", k, p[k].page);
      longs += p[k].duration >= 600 && lv_is_long(&xv, &p[k]);
    }
    CHECK(longs >= c / 2, "xv durations: %d of %d long", longs, c);
    CHECK(clips(p, c, "/preview.mp4") == c, "xv: %d clips for %d cards", clips(p, c, "/preview.mp4"), c);
    lv_posts_free(p, c);
    free(t);
    t = slurp("tests/booru/xv_video.html", &n);
    char mp4[1024];
    int nev = 0;
    CHECK(lv_xv_video(t, mp4, sizeof mp4, &nev) == 0 && strstr(mp4, "mp4_sd.mp4") && !nev, "xv mp4 %s", mp4);
    free(t);
    // (Rule34Video's longest: sorted by length)
    LvSite kv = {"Rule34Video", BK_KVS, "https://rule34video.com", NULL, 1, 0, NULL, NULL, "hentai", 1};
    lv_booru_url_ex(&kv, "longest", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "/tags/hentai/") && strstr(u, "sort_by=duration"), "kvs longest %s", u);
  }
  // the image sites: e-shuushuu (its API, a tag by its number) and booru.io
  {
    LvSite es = {"E-Shuushuu", BK_ESHUU, "https://e-shuushuu.net", NULL, 1, 0, NULL, NULL};
    LvSite bi = {"booru.io", BK_BOORUIO, "https://booru.io", NULL, 0, 0, NULL, NULL};
    CHECK(!lv_site_is_booru(&es) && !lv_site_is_booru(&bi), "image sites aren't boorus");
    char u[600];
    lv_booru_url_ex(&es, "#169 smile", LV_R_ALL, LV_SORT_TOP, 0, NULL, 2, u, sizeof u);
    CHECK(!strcmp(u, "https://e-shuushuu.net/api/v1/images?page=2&per_page=40&sort_by=favorites&tags=169"), "eshuu url %s", u);
    lv_booru_url_ex(&bi, "blonde_hair", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, u, sizeof u);
    CHECK(!strcmp(u, "https://booru.io/api/legacy/query/entity?query=blonde_hair"), "booruio url %s", u);
    lv_booru_url_ex(&bi, "blonde_hair", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, u, sizeof u);
    CHECK(!u[0], "booru.io has one page");
    size_t n;
    char *t = slurp("tests/booru/eshuushuu_tags.json", &n);
    char id[16] = "";
    CHECK(lv_esh_tag_id(t, n, "blonde_hair", id, sizeof id) == 0 && !strcmp(id, "#169"), "eshuu tag id %s", id);
    free(t);
    t = slurp("tests/booru/eshuushuu.json", &n);
    int c = 0;
    LvPost *p = lv_booru_parse(&es, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 30, "eshuu posts %d", c);
    for (int k = 0; p && k < c; k++) {
      CHECK(strstr(p[k].preview, "cdn.e-shuushuu.net/thumbs/") && p[k].width > 0 && p[k].tags && p[k].id > 0, "eshuu post %d", k);
      CHECK(!strchr(p[k].tags, '#') && !strstr(p[k].tags, "  "), "eshuu tags %d: %s", k, p[k].tags);
    }
    lv_posts_free(p, c);
    free(t);
    t = slurp("tests/booru/booruio.json", &n);
    p = lv_booru_parse(&bi, t, n, LV_R_ALL, &c);
    CHECK(p && c >= 40, "booruio posts %d", c);
    for (int k = 0; p && k < c; k++) {
      CHECK(strstr(p[k].preview, "/api/legacy/data/") && strstr(p[k].preview, "300x.jpg") && p[k].mid && strstr(p[k].mid, "600x.jpg") && p[k].tags[0] && !strchr(p[k].tags, '#'), "booruio post %d: %s", k, p[k].preview);
    }
    lv_posts_free(p, c);
    // (only general: the explicit ones left out by their tags)
    p = lv_booru_parse(&bi, t, n, LV_R_GENERAL, &c);
    int gen = c;
    lv_posts_free(p, c);
    CHECK(gen < 40, "booruio general only: %d", gen);
    free(t);
  }
  // a KVS video site (rule34video.com): its list page's cards, and a video page's MP4
  {
    LvSite kv = {"Rule34Video", BK_KVS, "https://rule34video.com", NULL, 1, 0, NULL, NULL, "hentai", 1};
    char u[600];
    lv_booru_url_ex(&kv, "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 2, u, sizeof u);
    CHECK(!strcmp(u, "https://rule34video.com/tags/hentai/?mode=async&function=get_block&block_id=custom_list_videos_common_videos&sort_by=post_date&from=2"), "kvs url %s", u);
    lv_booru_url_ex(&kv, "big_breasts", LV_R_ALL, LV_SORT_TOP, LV_SPAN_MONTH, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "/tags/big-breasts/") && strstr(u, "sort_by=rating_month"), "kvs search %s", u);
    size_t n;
    char *html = slurp("tests/booru/kvs_list.html", &n);
    int c = 0;
    LvPost *p = lv_booru_parse(&kv, html, n, LV_R_ALL, &c);
    CHECK(p && c >= 15, "kvs cards: %d", c);
    for (int k = 0; p && k < c; k++) {
      CHECK(lv_post_is_video(&p[k]) && !strncmp(p[k].file, "https://rule34video.com/video/", 30), "card %d page %s", k, p[k].file);
      CHECK(!strncmp(p[k].preview, "https://", 8) && strstr(p[k].preview, ".jpg") && p[k].mid && strstr(p[k].mid, "/preview.jpg") && !strstr(p[k].mid, "336x189"), "card %d preview %s", k, p[k].preview);
      CHECK(p[k].tags[0] && p[k].id > 0, "card %d tags", k);
    }
    CHECK(clips(p, c, "_preview.mp4") == c, "kvs: %d clips for %d cards", clips(p, c, "_preview.mp4"), c);
    lv_posts_free(p, c);
    free(html);
    html = slurp("tests/booru/kvs_video.html", &n);
    char mp4[1024];
    int nev = 0;
    CHECK(lv_kvs_video(html, mp4, sizeof mp4, &nev) == 0 && strstr(mp4, "_720p.mp4") && !nev, "kvs mp4 (720p) %s", mp4);
    CHECK(lv_kvs_video_of(html, mp4, sizeof mp4, &nev, 1) == 0 && (strstr(mp4, "_480p.mp4") || strstr(mp4, "_360")) && !nev, "kvs mp4 for its card %s", mp4);
    int pw = 0, ph = 0;
    CHECK(lv_page_size("<meta property=\"og:video:width\" content=\"1080\"/><meta property=\"og:video:height\" content=\"1920\"/>", &pw, &ph) && pw == 1080 && ph == 1920, "a page's size: %d x %d", pw, ph);
    CHECK(!lv_page_size("<meta property=\"og:video:width\" content=\"\"/>", &pw, &ph) && !lv_page_size("", &pw, &ph), "a size nobody said");
    CHECK(lv_video_few("https://a.b/flv/1/2/720p.mp4", mp4, sizeof mp4) == 0 && !strcmp(mp4, "https://a.b/flv/1/2/480p.mp4") && lv_video_few("https://a.b/1/480p.mp4", mp4, sizeof mp4) && lv_video_few(NULL, mp4, sizeof mp4), "its smaller copy");
    // a page tagged with one of the never-shown words: no video
    char *bad = malloc(n + 64);
    char *vt = strstr(html, "video_tags: '");
    CHECK(vt != NULL, "kvs page has video_tags");
    if (vt) {
      size_t at = (size_t)(vt - html) + 13;
      snprintf(bad, n + 64, "%.*sloli-elf, %s", (int)at, html, html + at);
      CHECK(lv_kvs_video(bad, mp4, sizeof mp4, &nev) != 0 && nev, "never-shown tags block the video");
    }
    // (a never-shown word in the site's menus, not the video's own tags: the video plays)
    snprintf(bad, n + 64, "<a href=\"/tags/young/\">x</a>%s", html);
    CHECK(lv_kvs_video(bad, mp4, sizeof mp4, &nev) == 0 && !nev, "the site's other tags don't block the video");
    // (a page without its own tag list: every /tags/ link counts, as before)
    CHECK(lv_kvs_video("<a href=\"/tags/loli-elf/\">x</a>", mp4, sizeof mp4, &nev) != 0 && nev, "never-shown /tags/ link blocks a page without video_tags");
    free(bad);
    free(html);
    // a wrapped address: its hash un-shuffled by the license code (checked against yt-dlp's way)
    char real[512];
    CHECK(lv_kvs_real_url("function/0/https://example.com/get_file/1/0123456789abcdef0123456789abcdefXYZ/4762000/4762964/4762964_480p.mp4/?br=1&rnd=1700000000", "$518401827061934", real, sizeof real) == 0 &&
          !strcmp(real, "https://example.com/get_file/1/592265a73af80efd49cbd17c46eb3081XYZ/4762000/4762964/4762964_480p.mp4/?br=1&rnd=1700000000"), "kvs license un-shuffle %s", real);
    const char *wrapped = "<script>var flashvars = { license_code: '$518401827061934', video_url: 'function/0/https://example.com/get_file/1/0123456789abcdef0123456789abcdefXYZ/4762000/4762964/4762964_480p.mp4/?br=1&rnd=1700000000', video_url_text: '480p' };</script>";
    CHECK(lv_kvs_video(wrapped, mp4, sizeof mp4, &nev) == 0 && !strcmp(mp4, real), "kvs wrapped page %s", mp4);
  }
  // working out what kind a site added by hand is, from its answers
  {
    size_t n1, n2, n3;
    char *e6 = slurp("tests/booru/e621.json", &n1), *dan = slurp("tests/booru/danbooru.json", &n2), *moe = slurp("tests/booru/moebooru.json", &n3);
    CHECK(lv_booru_probe(BK_E621, e6, n1) && !lv_booru_probe(BK_DANBOORU, e6, n1), "e621's answer is e621's kind only");
    CHECK(lv_booru_probe(BK_DANBOORU, dan, n2) && !lv_booru_probe(BK_E621, dan, n2), "danbooru's answer is danbooru's kind");
    CHECK(lv_booru_probe(BK_MOEBOORU, moe, n3), "moebooru's");
    CHECK(!lv_booru_probe(BK_GELBOORU, "<html>", 6), "a web page is no kind");
    free(e6); free(dan); free(moe);
    char u[256];
    lv_booru_probe_url(BK_GELBOORU, "https://example.org", u, sizeof u);
    CHECK(!strcmp(u, "https://example.org/index.php?page=dapi&s=post&q=index&json=1&limit=1"), "probe url: %s", u);
    int before = LV_NSITES;
    CHECK(lv_booru_add_site("My booru", BK_MOEBOORU, "https://my.example/") == 0 && LV_NSITES == before + 1, "added");
    CHECK(!strcmp(LV_SITES[before].base, "https://my.example") && !strcmp(LV_SITES[before].name, "My booru"), "its address, trimmed");
    lv_booru_url(&LV_SITES[before], "x", LV_R_ALL, LV_SORT_LATEST, 1, u, sizeof u);
    CHECK(!strncmp(u, "https://my.example/post.json?", 29), "its searches: %s", u);
    // one taken out: the others stay themselves, also once another's added
    CHECK(lv_booru_add_site("Second", BK_DANBOORU, "https://two.example") == 0 && lv_booru_add_site("Third", BK_E621, "https://three.example") == 0, "two more");
    CHECK(lv_booru_remove_site(before) == 0 && LV_NSITES == before + 2, "the first taken out");
    CHECK(lv_booru_add_site("Fourth", BK_GELBOORU, "https://four.example") == 0, "another in its room");
    CHECK(!strcmp(LV_SITES[before].name, "Second") && !strcmp(LV_SITES[before].base, "https://two.example") && LV_SITES[before].kind == BK_DANBOORU, "the second, a place up: %s", LV_SITES[before].name);
    CHECK(!strcmp(LV_SITES[before + 1].name, "Third") && !strcmp(LV_SITES[before + 1].base, "https://three.example") && LV_SITES[before + 1].kind == BK_E621, "the third: %s", LV_SITES[before + 1].name);
    CHECK(!strcmp(LV_SITES[before + 2].name, "Fourth"), "the fourth: %s", LV_SITES[before + 2].name);
    CHECK(lv_booru_remove_site(LV_NBUILTIN - 1) != 0 && lv_booru_remove_site(LV_NSITES) != 0 && lv_booru_remove_site(-1) != 0, "not one that's built in, nor one that isn't there");
    int room = 0;
    while (LV_NSITES < LV_MAX_SITES && lv_booru_add_site("More", BK_MOEBOORU, "https://more.example") == 0) room++;
    CHECK(lv_booru_add_site("More", BK_MOEBOORU, "https://more.example") != 0 && LV_NSITES == LV_MAX_SITES, "full is said");
    CHECK(LV_MAX_SITES - LV_NBUILTIN >= 15 && LV_MAX_SITES <= 128, "as much room for your own as there ever was (%d)", LV_MAX_SITES - LV_NBUILTIN);
    LV_NSITES = before;
  }
  // Top's spans and an account's key
  {
    char u[1024];
    lv_booru_url_ex(site("Danbooru"), "blue_hair", LV_R_ALL, LV_SORT_TOP, LV_SPAN_WEEK, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "order%3Ascore+age%3A%3C1w"), "danbooru's week: %s", u);
    lv_booru_url_ex(site("e621"), "", LV_R_ALL, LV_SORT_TOP, LV_SPAN_DAY, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "date%3Aday"), "e621's day: %s", u);
    lv_booru_url_ex(site("Yande.re"), "", LV_R_ALL, LV_SORT_TOP, LV_SPAN_MONTH, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "date%3A%3E%3D20"), "moebooru's month: %s", u);
    lv_booru_url_ex(site("Danbooru"), "x", LV_R_ALL, LV_SORT_LATEST, LV_SPAN_WEEK, NULL, 1, u, sizeof u);
    CHECK(!strstr(u, "age%3A"), "a span only for Top: %s", u);
    lv_booru_url_ex(site("Gelbooru"), "x", LV_R_ALL, LV_SORT_LATEST, 0, "12345 abc+def", 2, u, sizeof u);
    CHECK(strstr(u, "https://gelbooru.com/index.php?page=dapi") && strstr(u, "&pid=1") && strstr(u, "&user_id=12345&api_key=abc%2Bdef"), "gelbooru's key: %s", u);
    CHECK(site("Rule34") && site("Rule34")->needs_key && !site("Danbooru")->needs_key, "which need a key");
    // a site that's a slice of another: its preset tags first
    lv_booru_url_ex(site("Danbooru Comics"), "blue_hair", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "danbooru.donmai.us/posts.json") && strstr(u, "tags=comic+blue_hair"), "danbooru comics: %s", u);
    lv_booru_url_ex(site("Xbooru Comics"), "", LV_R_ALL, LV_SORT_LATEST, 0, NULL, 1, u, sizeof u);
    CHECK(strstr(u, "xbooru.com") && strstr(u, "tags=comic"), "xbooru comics: %s", u);
  }
  // the JSON reader
  const char *js = "{\"a\":[1,2,{\"b\":\"x\\u00e9\\\"y\"}],\"c\":-3.5,\"d\":true,\"e\":null,\"f\":\"\\ud83d\\ude00\"}";
  Json j;
  CHECK(json_parse(&j, js, strlen(js)) == 0, "parse");
  char b[64];
  CHECK(json_gn(&j, 0, "c") == -3.5, "number");
  CHECK(json_gn(&j, 0, "d") == 1, "true");
  int a = json_get(&j, 0, "a");
  CHECK(j.t[a].size == 3 && json_num(&j, json_at(&j, a, 1)) == 2, "array");
  CHECK(!strcmp(json_gs(&j, json_at(&j, a, 2), "b", b, sizeof b), "x\xc3\xa9\"y"), "escapes: %s", b);
  CHECK(!strcmp(json_gs(&j, 0, "f", b, sizeof b), "\xf0\x9f\x98\x80"), "surrogates");
  CHECK(json_get(&j, 0, "zz") < 0 && !json_gs(&j, 0, "e", b, sizeof b)[0], "missing and null");
  // (a buffer as long as the text holds all of it; one that's too short never ends in half a character)
  char x[8];
  CHECK(!strcmp(json_str(&j, json_get(&j, 0, "c"), x, 5), "-3.5"), "an exact fit: %s", x);
  CHECK(!strcmp(json_gs(&j, json_at(&j, a, 2), "b", x, 6), "x\xc3\xa9\"y"), "an exact fit, unescaped: %s", x);
  CHECK(!strcmp(json_gs(&j, json_at(&j, a, 2), "b", x, 3), "x"), "cut before a character that doesn't fit: %s", x);
  CHECK(!strcmp(json_gs(&j, 0, "f", x, 5), "\xf0\x9f\x98\x80") && !json_gs(&j, 0, "f", x, 4)[0], "four bytes, or none");
  { // (one after another: an array's, an object's values)
    int n = 0, sum = 0;
    for (int k = json_at(&j, a, 0); k >= 0; k = json_next(&j, a, k)) { n++; sum += j.t[k].type; }
    CHECK(n == 3 && sum == J_NUM * 2 + J_OBJ, "a list, one after another: %d", n);
    n = 0;
    for (int k = json_at(&j, 0, 0); k >= 0; k = json_next(&j, 0, k), n++) CHECK(k == json_at(&j, 0, n), "the %d-th value", n);
    CHECK(n == 5, "an object's values: %d", n);
  }
  json_free(&j);
  { // (a text cut in the middle of a character)
    static const char *cut = "[\"ab\xe2\x82\xac\"]";
    CHECK(json_parse(&j, cut, strlen(cut)) == 0 && !strcmp(json_str(&j, 1, x, 5), "ab") && !strcmp(json_str(&j, 1, x, 6), "ab\xe2\x82\xac"), "plain text cut: '%s'", x);
    json_free(&j);
  }
  CHECK(json_parse(&j, "[1,2", 4) != 0, "truncated is an error");
  CHECK(json_parse(&j, "<!DOCTYPE html>", 15) != 0, "a web page is an error");

  check_kind("danbooru", site("Danbooru"), 5);
  check_kind("moebooru", site("Konachan"), 5);
  // (four of these five are tagged "young": never shown)
  check_kind("e621", site("e621"), 1);
  check_kind("gelbooru", site("Safebooru"), 5);
  check_kind("sakugabooru", site("Sakugabooru"), 5);

  // searches: what's never searched for is dropped; ratings and orders become the site's words
  char q[256], url[2048];
  CHECK(!strcmp(lv_booru_clean("blue_hair Loli -shota smile ~cub", q, sizeof q), "blue_hair smile"), "clean: %s", q);
  lv_booru_url(site("Danbooru"), "blue_hair loli", LV_R_GENERAL | LV_R_SENSITIVE, LV_SORT_TOP, 2, url, sizeof url);
  CHECK(!strcmp(url, "https://danbooru.donmai.us/posts.json?limit=40&page=2&tags=blue_hair+rating%3Ag%2Cs+order%3Ascore"), "danbooru url: %s", url);
  lv_booru_url(site("Yande.re"), "", LV_R_GENERAL | LV_R_SENSITIVE, LV_SORT_RANDOM, 1, url, sizeof url);
  CHECK(!strcmp(url, "https://yande.re/post.json?limit=40&page=1&tags=-rating%3Aq+-rating%3Ae+order%3Arandom"), "moebooru url: %s", url);
  lv_booru_url(site("Xbooru"), "a b", LV_R_ALL, LV_SORT_TOP, 3, url, sizeof url);
  CHECK(!strcmp(url, "https://xbooru.com/index.php?page=dapi&s=post&q=index&json=1&limit=40&pid=2&tags=a+b+sort%3Ascore"), "gelbooru url: %s", url);
  lv_booru_url(site("e621"), "", LV_R_EXPLICIT, LV_SORT_HOT, 1, url, sizeof url);
  CHECK(!strcmp(url, "https://e621.net/posts.json?limit=40&page=1&tags=-rating%3As+-rating%3Aq+order%3Ahot"), "e621 url: %s", url);

  printf(fails ? "%d FAILED\n" : "booru: all passed\n", fails);
  return fails != 0;
}
