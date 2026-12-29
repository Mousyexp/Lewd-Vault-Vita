// The sites' readers when memory runs out: every saved answer (tests/booru, tests/manga) read again and again, each time
// with another call for memory failing (tests/scarce.h), then with all of them failing from that one on. What comes back
// is whole or isn't there: a post or a book exactly as it is with memory enough, a chapter's pages all of them or none.
// Run from the repository's root; LV_ALL=1: every single call (otherwise some of a long list's are skipped).
#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef fopen
#undef fread
#undef fclose
#include "../src/core/booru.h"
#include "../src/core/manga.h"
#include <stdarg.h>

static struct { int on, all, hit; long at, n; } F;
static int fails(void) {
  if (!F.on) return 0;
  if (++F.n == F.at) F.hit = 1;
  else if (!F.all || F.n < F.at) return 0;
  return 1;
}
void *s_malloc(size_t n) { return fails() ? NULL : malloc(n); }
void *s_calloc(size_t a, size_t b) { return fails() ? NULL : calloc(a, b); }
void *s_realloc(void *p, size_t n) { return fails() ? NULL : realloc(p, n); }
char *s_strdup(const char *s) { return fails() ? NULL : strdup(s); }

static int bad;
static char now_[200];
#define SAY(...) do { if (bad++ < 20) { printf("scarce readers: %s: ", now_); printf(__VA_ARGS__); printf("\n"); } } while (0)

// what a reader gave back, a line each
typedef struct { char *l[1200]; int n, r; } Got;
static void put(Got *g, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Got *g, const char *fmt, ...) {
  va_list a;
  va_start(a, fmt);
  if (g->n < 1200 && vasprintf(&g->l[g->n], fmt, a) >= 0) g->n++;
  va_end(a);
}
static void drop(Got *g) { for (int k = 0; k < g->n; k++) free(g->l[k]); *g = (Got){0}; }

enum { POSTS, ITEM, MD_LIST, MD_FEED, MD_PAGES, EH_GDATA, EH_PAGES, MS_LIST, MS_CHAPS, MS_GALLERY, MS_PAGES, HH_LIST, HH_PAGES, STRIPS };
typedef struct { const char *file; int how, kind, src; const char *base, *text; } Case; // (text: in place of a file)
static const Case CASES[] = {
  {"booru/danbooru.json", POSTS, BK_DANBOORU}, {"booru/gelbooru.json", POSTS, BK_GELBOORU}, {"booru/moebooru.json", POSTS, BK_MOEBOORU},
  {"booru/sakugabooru.json", POSTS, BK_MOEBOORU}, {"booru/e621.json", POSTS, BK_E621}, {"booru/eshuushuu.json", POSTS, BK_ESHUU},
  {"booru/booruio.json", POSTS, BK_BOORUIO}, {"booru/fourchan_catalog.json", POSTS, BK_4CHAN, 0, "https://a.4cdn.org/h"},
  {"booru/booruorg_list.html", POSTS, BK_BOORUORG}, {"booru/hcity_list.html", POSTS, BK_HCITY}, {"booru/hcloud_list.html", POSTS, BK_HCLOUD},
  {"booru/hgasm_list.html", POSTS, BK_HGASM}, {"booru/hmama_list.html", POSTS, BK_HMAMA}, {"booru/hmoon_list.html", POSTS, BK_HMOON},
  {"booru/hocean_rss.xml", POSTS, BK_HOCEAN}, {"booru/hworld_list.html", POSTS, BK_HWORLD}, {"booru/kvs_list.html", POSTS, BK_KVS},
  {"booru/mio_list.json", POSTS, BK_MIO, 0, "https://miohentai.com"}, {"booru/xv_list.html", POSTS, BK_XV},
  {"booru/hcity_episode.html", ITEM, BK_HCITY}, {"booru/hcloud_episode.html", ITEM, BK_HCLOUD}, {"booru/hgasm_episode.html", ITEM, BK_HGASM},
  {"booru/hworld_episode.html", ITEM, BK_HWORLD}, {"booru/mio_episode.html", ITEM, BK_MIO}, {"booru/booruorg_view.html", ITEM, BK_BOORUORG},
  {"booru/hocean_watch.html", ITEM, BK_HOCEAN}, {"booru/cards_list.html", POSTS, BK_CARDS, 0, "https://rule34s.com"}, {"booru/cards_page.html", ITEM, BK_CARDS, 0, "https://rule34s.com"}, {"booru/hmama_episode.html", ITEM, BK_HMAMA},
  {"booru/gelbooru_page.html", POSTS, BK_GELBOORU, 2, "https://gelbooru.com"}, {"booru/pixiv_list.json", POSTS, BK_PIXIV, 0, "https://www.pixiv.net"},
  {"booru/nozomi_post.json", ITEM, BK_NOZOMI, 0, "https://nozomi.la"}, {"booru/kusowanka_page.html", POSTS, BK_KUSO, 0, "https://kusowanka.com"}, {"booru/kusowanka_page.html", ITEM, BK_KUSO, 0, "https://kusowanka.com"},
  {"booru/hentaibros_page.html", ITEM, BK_CARDS, 0, "https://hentaibros.net"}, {"booru/hanimu_videos.json", POSTS, BK_HANIMU, 0, "https://hanimu.tv"}, {"booru/hentaiyoga_search.html", POSTS, BK_HYOGA, 0, "https://hentai.yoga"},
  {"manga/omegascans_list.json", MS_LIST, 0, MS_OMEGA}, {"manga/omegascans_list.json", MS_CHAPS, 0, MS_OMEGA}, {"manga/omegascans_list.json", MS_PAGES, 0, MS_OMEGA},
  {"manga/hentai18_book.html", MS_PAGES, 0, MS_EAHENTAI}, {"manga/hentai18_book.html", MS_PAGES, 0, MS_HENTALK}, {"manga/hentai18_book.html", MS_PAGES, 0, MS_2HENTAI},
  {"manga/mangadex_list.json", MD_LIST}, {"manga/mangadex_feed.json", MD_FEED}, {"manga/mangadex_athome.json", MD_PAGES},
  {"manga/ehentai_gdata.json", EH_GDATA}, {"manga/ehentai_gallery.html", EH_PAGES},
  {"manga/comicporn_list.html", MS_LIST, 0, MS_COMICPORN}, {"manga/comicporn_gallery.html", MS_GALLERY, 0, MS_COMICPORN},
  {"a series' chapters", MS_CHAPS, 0, MS_MANHWA18, NULL, "<a href=\"/genre/drama\">Drama</a><a href=\"/webtoon/a-tale/chapter-3\">Chapter 3</a>"
                                                         "<a href=\"/webtoon/a-tale/chapter-2\">Chapter 2</a><a href=\"/webtoon/a-tale/chapter-1\">Chapter 1</a>"},
  // (a webtoon's strips: many bands each, past the first room for addresses)
  {"a webtoon", MS_PAGES, 0, MS_HWEBTOON, NULL, "<img src=\"/assets/images/chapters/x/chapter-1/1.webp\" width=\"700\" height=\"99000\">"
                                                "<img src=\"/assets/images/chapters/x/chapter-1/2.webp\" width=\"700\" height=\"99000\">"},
  {"a list of torrents", POSTS, BK_DEBRID, 0, "https://sukebei.nyaa.si", "<item><title>[a] Copper Sky - 01 [720p]</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/1</guid><nyaa:seeders>9</nyaa:seeders><nyaa:infoHash>0123456789abcdef0123456789abcdef01234561</nyaa:infoHash></item>"
                                                                         "<item><title>[a] Copper Sky - 02 [1080p]</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/2</guid><nyaa:seeders>9</nyaa:seeders><nyaa:infoHash>0123456789abcdef0123456789abcdef01234562</nyaa:infoHash></item>"},
  {"strips measured, then cut", STRIPS, 0, 0, NULL, "x"},
  {"HentaiHand's list", HH_LIST, 0, 0, NULL, "{\"data\":[{\"slug\":\"a\",\"title\":\"A\",\"image_url\":\"https://x/a.jpg\",\"pages\":3},{\"slug\":\"b\",\"title\":\"B\",\"image_url\":\"https://x/b.jpg\",\"pages\":4}]}"},
  {"HentaiHand's pictures", HH_PAGES, 0, 0, NULL, "{\"images\":[{\"page\":1,\"source_url\":\"https://x/1.jpg\"},{\"page\":2,\"source_url\":\"https://x/2.jpg\"}]}"},
};
static int all_or_none(int how) { return how == MD_PAGES || how == EH_PAGES || how == MS_GALLERY || how == MS_PAGES || how == HH_PAGES || how == STRIPS; }

static LvBook books[200];
static LvChapter chaps[600];
static char gid[40];
static void read_it(const Case *c, const char *t, size_t n, Got *g) {
  const LvSite s = {c->file, c->kind, c->base ? c->base : "https://example.com", NULL, 1, c->how == POSTS ? c->src : 0}; // (src: needs_key, of a picture site)
  char **u = NULL;
  int total = 0, nb = 0, nc = 0;
  LvPost p = {0}, *ps = NULL;
  if (c->how == ITEM) { p.preview = strdup(""); p.sample = strdup(""); p.file = strdup(""); p.page = strdup("https://example.com/x"); p.source = strdup(""); p.tags = strdup("x"); }
  F.n = 0; F.hit = 0; F.on = 1;
  switch (c->how) {
    case POSTS: ps = lv_booru_parse(&s, t, n, LV_R_ALL, &g->r); break;
    case ITEM: g->r = lv_item_check(&s, &p, t); break;
    case MD_LIST: g->r = nb = lv_md_parse_list(t, n, books, 40, &total); break;
    case MD_FEED: g->r = nc = lv_md_parse_feed(t, n, chaps, 100, &total); break;
    case MD_PAGES: g->r = lv_md_parse_pages(t, n, &u); break;
    case EH_GDATA: g->r = nb = lv_eh_parse_gdata(t, n, books, 40); break;
    case EH_PAGES: g->r = lv_eh_parse_gallery(t, gid, &u); break;
    case MS_LIST: g->r = nb = lv_ms_parse_list(c->src, t, books, 64); break;
    case MS_CHAPS: g->r = nc = lv_ms_parse_chapters(c->src, t, "/webtoon/a-tale", chaps, 600); break;
    case MS_GALLERY: g->r = lv_ms_parse_gallery(c->src, t, &u); break;
    case MS_PAGES: g->r = lv_ms_parse_pages(c->src, t, &u); break;
    case STRIPS: { // (it's as it was, or cut: never something between)
      static const int size[3][2] = {{1440, 10000}, {1440, 9000}, {1440, 700}};
      F.on = 0; u = malloc(3 * sizeof *u);
      for (int k = 0; k < 3; k++) { char a[60]; snprintf(a, sizeof a, "https://x.example/%d.jpg", k); u[k] = strdup(a); }
      F.on = 1; g->r = lv_strips_cut(&u, 3, size);
      if (F.hit && g->r == 3) { F.on = 0; for (int k = 0; k < 3; k++) if (!u[k] || strchr(u[k], '#')) SAY("not cut, and strip %d isn't as it was", k); lv_strings_free(u, 3); u = NULL; g->r = 0; }
      break;
    }
    case HH_LIST: g->r = nb = lv_hh_parse_list(t, n, books, 40); break;
    case HH_PAGES: g->r = lv_hh_parse_images(t, n, &u); break;
  }
  F.on = 0;
  if (c->how == POSTS) {
    if (!ps && g->r) SAY("%d posts, and no list of them", g->r);
    for (int k = 0; ps && k < g->r; k++) {
      const LvPost *q = &ps[k];
      if (!q->preview || !q->sample || !q->file || !q->page || !q->source || !q->tags) SAY("a post with a text missing: no. %d", k);
      else put(g, "%lld %s %s %s %s %s [%s] %s %dx%d %d %d %d %d", q->id, q->preview, q->sample, q->file, q->page, q->source, q->tags, q->ext, q->width, q->height, q->score, q->rating, q->duration, q->site1);
    }
    lv_posts_free(ps, ps ? g->r : 0);
  } else if (c->how == ITEM) {
    if (!p.preview || !p.sample || !p.file || !p.page || !p.source || !p.tags) SAY("its page read, and a text of it's gone");
    else if (g->r > 0) put(g, "%s %s %s [%s] %d", p.preview, p.sample, p.file, p.tags, p.duration);
    lv_post_let(&p);
  } else if (all_or_none(c->how)) {
    if (g->r > 0 && !u) SAY("%d pages, and no list of them", g->r);
    if (g->r <= 0 && u) SAY("no pages, it says, and there's a list");
    for (int k = 0; u && k < g->r; k++) if (u[k]) put(g, "%s", u[k]); else SAY("page %d of %d has no address", k + 1, g->r);
    if (g->r > 0) lv_strings_free(u, g->r);
  }
  for (int k = 0; k < nb; k++) put(g, "%s %s [%s] %s {%s} %d", books[k].id, books[k].token, books[k].title, books[k].cover, books[k].tags, books[k].pages);
  for (int k = 0; k < nc; k++) put(g, "%s [%s] %d", chaps[k].id, chaps[k].label, chaps[k].pages);
}

int main(void) {
  long tried = 0;
  for (size_t i = 0; i < sizeof CASES / sizeof *CASES && bad < 20; i++) {
    const Case *c = &CASES[i];
    char *t = NULL;
    size_t n = 0;
    if (c->text) { t = strdup(c->text); n = strlen(t); }
    else {
      char p[300];
      snprintf(p, sizeof p, "tests/%s", c->file);
      FILE *f = fopen(p, "rb");
      if (!f) { printf("scarce readers: no %s\n", p); return 1; }
      t = malloc(4 << 20);
      n = fread(t, 1, (4 << 20) - 1, f);
      t[n] = 0;
      fclose(f);
    }
    if (c->kind == BK_HOCEAN && c->how == POSTS) { // (as many as it reads of its feed, no more: one left out isn't made up for by another)
      char *e = t;
      for (int k = 0; e && k <= 24; k++) e = strstr(e + 1, "<item>");
      if (e) { *e = 0; n = (size_t)(e - t); }
    }
    if (c->how == EH_PAGES) { const char *s = strstr(t, "https://e-hentai.org/s/"), *e = s ? strchr(s + 23, '/') : NULL; if (e) snprintf(gid, sizeof gid, "%.*s", (int)strcspn(e + 1, "-"), e + 1); }
    Got want = {0};
    F.at = 0; F.all = 0;
    snprintf(now_, sizeof now_, "%s, nothing failing", c->file);
    read_it(c, t, n, &want);
    if (!want.n) SAY("nothing in it (%d)", want.r);
    const int whole = want.n;
    if (c->kind == BK_4CHAN) { // (its catalog comes whole: one left out of its first page makes room for the second's first)
      const LvSite s = {c->file, c->kind, c->base, NULL, 1};
      char url[2000];
      Got more = {0};
      lv_booru_url_ex(&s, "", LV_R_ALL, LV_SORT_LATEST, LV_SPAN_ALL, NULL, 2, url, sizeof url);
      read_it(c, t, n, &more);
      for (int k = 0; k < more.n; k++) put(&want, "%s", more.l[k]);
      drop(&more);
      lv_booru_url_ex(&s, "", LV_R_ALL, LV_SORT_LATEST, LV_SPAN_ALL, NULL, 1, url, sizeof url);
    }
    if (getenv("LV_SHOW")) printf("%s: %d, %ld calls for memory\n", c->file, whole, F.n);
    const int step = getenv("LV_ALL") ? 1 : 11;
    for (F.all = 0; F.all < 2; F.all++)
      for (F.at = 1; bad < 20; F.at += F.at < 20 ? 1 : step, tried++) {
        Got is = {0};
        snprintf(now_, sizeof now_, "%s, %s no. %ld failing", c->file, F.all ? "all calls from" : "call", F.at);
        read_it(c, t, n, &is);
        const int hit = F.hit;
        if (all_or_none(c->how) && is.n && is.n != whole) SAY("%d pages of %d, unsaid", is.n, whole);
        // (what's there is as it should be; some may be left out, or stand further down, where the page has them once more)
        for (int k = 0; k < is.n; k++) {
          int w = k < want.n && !strcmp(is.l[k], want.l[k]) ? k : 0;
          while (w < want.n && strcmp(is.l[k], want.l[w])) w++;
          if (w >= want.n || (all_or_none(c->how) && w != k)) { SAY("isn't as it should be: %.400s", is.l[k]); break; }
        }
        if (!hit && is.n != whole) SAY("nothing failed, and there's %d of %d", is.n, whole);
        drop(&is);
        if (!hit) break;
      }
    drop(&want);
    free(t);
  }
  if (!bad) printf("scarce readers: all passed (%ld times read)\n", tried);
  return bad != 0;
}
