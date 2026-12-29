// The site and comic readers, and the vault's own files, fed cut short and scrambled copies of the
// saved answers and the golden vault: none may crash or read past the end. A quick pass here; the
// same with -fsanitize=address,undefined finds what a crash alone wouldn't.
#include "../src/core/booru.h"
#include "../src/core/manga.h"
#include "../src/core/vault.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned rs = 12345; // (a fixed seed: the same runs every time)
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static char *slurp(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f,0,SEEK_END); long l = ftell(f); fseek(f,0,SEEK_SET); char *b = malloc(l+1); if (fread(b,1,l,f)!=(size_t)l) l=0; b[l]=0; fclose(f); *n=l; return b; }
static void freeurls(char **u, int n) { if (n > 0 && u) { for (int k = 0; k < n; k++) free(u[k]); } free(u); }
static void run(const char *t, size_t n) {
  for (int s = 0; s < LV_NSITES; s++) { int c = 0; LvPost *p = lv_booru_parse(&LV_SITES[s], t, n, 15, &c); if (p) lv_posts_free(p, c); }
  for (int s = 0; s < LV_NSITES; s++) if (lv_site_checks_items(&LV_SITES[s])) { // (each as the page of one of its posts)
    LvPost p = {.id = 1, .preview = strdup(""), .sample = strdup(""), .file = strdup(""), .page = strdup("https://x.example/some-show-episode-3"), .source = strdup(""), .tags = strdup("x"), .from = strdup("")};
    lv_item_check(&LV_SITES[s], &p, t);
    lv_post_let(&p);
  }
  { char f[600]; lv_file_find("https://gelbooru.com/index.php?page=post&s=view&id=11", t, f, sizeof f); lv_file_find("https://www.pixiv.net/ajax/illust/9001", t, f, sizeof f); }
  static LvBook bk[64]; static LvChapter ch[256]; char **u = NULL; int r; char out[1024]; long long g[64]; char tk[64][16]; int tot;
  for (int m = 0; m < MS_N; m++) {
    lv_ms_parse_list(m, t, bk, 64);
    u = NULL; r = lv_ms_parse_gallery(m, t, &u); freeurls(u, r);
    lv_ms_parse_chapters(m, t, "https://x.example/book/1", ch, 256);
    u = NULL; r = lv_ms_parse_pages(m, t, &u); freeurls(u, r);
  }
  lv_hh_parse_list(t, n, bk, 64); u = NULL; r = lv_hh_parse_images(t, n, &u); freeurls(u, r);
  lv_md_parse_list(t, n, bk, 64, &tot); lv_md_parse_feed(t, n, ch, 256, &tot); u = NULL; r = lv_md_parse_pages(t, n, &u); freeurls(u, r);
  lv_eh_parse_list(t, g, tk, 64); lv_eh_parse_gdata(t, n, bk, 64); u = NULL; r = lv_eh_parse_gallery(t, "123", &u); freeurls(u, r);
  lv_eh_parse_page(t, out, sizeof out); lv_eh_parse_reload(t, out, sizeof out);
}
static void put(const char *p, const char *b, size_t n) { FILE *f = fopen(p, "wb"); fwrite(b, 1, n, f); fclose(f); }
static void mutate(const char *src, const char *dst) {
  size_t n; char *o = slurp(src, &n); if (!o) return;
  size_t m = rnd() % 3 ? n : rnd() % (n + 1);
  static const char sp[] = "\",\r\n;\xEF\xBB\xBF-9 x";
  int flips = rnd() % 12;
  for (int f = 0; f < flips && m; f++) o[rnd() % m] = sp[rnd() % (sizeof sp - 1)];
  put(dst, o, m); free(o);
}

static void fuzz_vault(const char *golden, const char *tmp, int iters) { // (paths under 600)
  char gi[700], gv[700], ti[700], tv[700], cmd[1400];
  snprintf(cmd, sizeof cmd, "rm -rf '%s' && cp -r '%s' '%s'", tmp, golden, tmp);
  if (system(cmd) != 0) { printf("FAIL: copy %s\n", golden); exit(1); }
  snprintf(gi, sizeof gi, "%s/index.csv", golden); snprintf(gv, sizeof gv, "%s/views.csv", golden);
  snprintf(ti, sizeof ti, "%s/index.csv", tmp); snprintf(tv, sizeof tv, "%s/views.csv", tmp);
  for (int i = 0; i < iters; i++) {
    mutate(gi, ti); mutate(gv, tv);
    LvVault v; const char *why = NULL;
    lv_vault_init(&v, tmp);
    if (lv_vault_load(&v, &why) == 0) {
      LvSearch s; lv_search_compile("a -b ~c tag:x", &s);
      for (int k = 0; k < v.n; k++) { lv_search_match(&s, &v.items[k]); lv_views_of(&v, &v.items[k]); }
      char *x = lv_index_csv(&v); free(x); x = lv_views_csv(&v); free(x);
    }
    lv_vault_free(&v);
  }
}
static const char *const PAGES[] = {
  "tests/booru/booruio.json",
  "tests/booru/gelbooru_page.html",
  "tests/booru/hentaibros_page.html", "tests/booru/hanimu_videos.json", "tests/booru/hentaiyoga_search.html",
  "tests/booru/kusowanka_page.html",
  "tests/booru/nozomi_post.json",
  "tests/booru/pixiv_list.json",
  "tests/booru/booruorg_list.html",
  "tests/booru/booruorg_view.html",
  "tests/booru/fourchan_catalog.json",
  "tests/booru/danbooru.json",
  "tests/booru/e621.json",
  "tests/booru/eshuushuu.json",
  "tests/booru/eshuushuu_tags.json",
  "tests/booru/gelbooru.json",
  "tests/booru/hcity_episode.html",
  "tests/booru/hcity_list.html",
  "tests/booru/hcloud_episode.html",
  "tests/booru/hcloud_list.html",
  "tests/booru/hgasm_episode.html",
  "tests/booru/hgasm_list.html",
  "tests/booru/hmama_episode.html",
  "tests/booru/hmama_list.html",
  "tests/booru/hmama_player.html",
  "tests/booru/hmama_players.json",
  "tests/booru/hmoon_list.html",
  "tests/booru/hmoon_video.html",
  "tests/booru/hocean_rss.xml",
  "tests/booru/hocean_watch.html",
  "tests/booru/hworld_episode.html",
  "tests/booru/hworld_list.html",
  "tests/booru/kvs_list.html",
  "tests/booru/mio_episode.html",
  "tests/booru/mio_list.json",
  "tests/booru/kvs_video.html",
  "tests/booru/moebooru.json",
  "tests/booru/sakugabooru.json",
  "tests/booru/xv_list.html",
  "tests/booru/xv_video.html",
  "tests/manga/comicporn_gallery.html",
  "tests/manga/comicporn_list.html",
  "tests/manga/ehentai_gallery.html",
  "tests/manga/ehentai_gdata.json",
  "tests/manga/ehentai_list.html",
  "tests/manga/ehentai_page.html",
  "tests/manga/fac_list.html",
  "tests/manga/mangadex_athome.json",
  "tests/manga/mangadex_feed.json",
  "tests/manga/mangadex_list.json",
  "tests/manga/hentai18_book.html",
  "tests/manga/omegascans_list.json",
  NULL};
int main(int argc, char **argv) {
  const char *fixtures = argc > 1 ? argv[1] : "tests/fixtures";
  int iters = argc > 2 ? atoi(argv[2]) : 40;
  for (int a = 0; PAGES[a]; a++) {
    size_t n; char *orig = slurp(PAGES[a], &n);
    if (!orig) { printf("FAIL: %s missing\n", PAGES[a]); return 1; }
    char *t = malloc(n + 1); memcpy(t, orig, n + 1); run(t, n); free(t);
    for (int i = 0; i < iters; i++) {
      size_t m = n ? rnd() % (n + 1) : 0; // (cut short)
      char *b = malloc(m + 1); memcpy(b, orig, m); b[m] = 0;
      static const char sp[] = "\"{}[]<>:,\\'= \n0";
      int flips = rnd() % 8;
      for (int f = 0; f < flips && m; f++) b[rnd() % m] = sp[rnd() % (sizeof sp - 1)]; // (scrambled)
      run(b, strlen(b)); free(b);
    }
    free(orig);
  }
  char golden[600], tmp[600];
  snprintf(golden, sizeof golden, "%s/golden-vault", fixtures);
  snprintf(tmp, sizeof tmp, "%s/lv-vita-fuzz-vault", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
  fuzz_vault(golden, tmp, iters * 10);
  printf("fuzz: all passed\n");
  return 0;
}
