// Torrents' names, which of them are wanted, and the five Debrid services as debrid.c asks them: all made up here, no network.
#include "../src/core/debrid.c"
#include "../src/core/shows.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define H "0123456789abcdef0123456789abcdef01234567"
static const char TB[] = "01234567-89ab-cdef-0123-456789abcdef", RD[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567ABCDEFGHIJKLMNOPQRST",
  AD[] = "ad:abcDEF123456abcDEF12", PM[] = "pm:abcdef123456wxyz", DL[] = "dl:abc-DEF_123.456abcDEF123456abcDEF123";
static const char *const KEYS[5] = {TB, RD, AD, PM, DL};

// ---------- the services ----------
static struct { int ready, badkey, deny, adds, picks, polls, gone, chosen, junk, stuck, st, outs, bare, lost, lost_st, more, late; const char *file2, *says; } sv; // (says, st: that to whatever's asked)
static char why[LV_WHY];
char *lv_http_why(LvHttp *h) { (void)h; return why; }
static int naps, stages, kbs, seeds, left, quickest;
static LvDebridWait *waits; // (NULL: as a preview or a list would ask)
int usleep(useconds_t us) {
  (void)us; naps++;
  if (waits) { stages |= 1 << waits->stage; if (waits->kbs > kbs) kbs = waits->kbs; if (waits->seeds > seeds) seeds = waits->seeds; if (waits->left >= 0) { left = waits->left; if (left < quickest) quickest = left; } if (waits->lost) stages |= 1 << 20; }
  return 0;
}
int lv_http_req(LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err) {
  (void)h; (void)max; (void)cancel; (void)err;
  char a[1500] = ""; int st = 200;
  const char *body = rq && rq->body ? rq->body : "";
  const int open_ = strstr(url, "/speedtest") != NULL;
  const char *tag = rq && rq->headers ? strstr(rq->headers[0], ":") : NULL;
  CHECK(open_ || (tag && !strchr(tag + 1, ':')), "how the key's kept was sent along: %s", tag ? tag : "");
  CHECK(rq && (open_ ? !rq->headers : rq->headers && !strncmp(rq->headers[0], "Authorization: Bearer ", 22)), open_ ? "a key sent to %s" : "no key sent to %s", url);
  const char *f2 = sv.file2 ? sv.file2 : "Copper Sky - 02.mkv";
  // (answers that don't come, or say it's got too much to do: `lost` of them once it has been looked at five times)
  if (sv.lost > 0 && sv.polls >= 5) { sv.lost--; *n = 0; *out = NULL; if (sv.lost_st < 0) *err = "No answer"; return sv.lost_st; }
  if (sv.says) { st = sv.st; snprintf(a, sizeof a, "%s", sv.says); }
  else if (sv.badkey) {
    st = strstr(url, "premiumize") ? 200 : 401;
    snprintf(a, sizeof a, "%s", strstr(url, "alldebrid") ? "{\"status\":\"error\",\"error\":{\"code\":\"AUTH_BAD_APIKEY\",\"message\":\"x\"}}" : strstr(url, "premiumize") ? "{\"status\":\"error\",\"code\":\"authentication_failed\",\"message\":\"x\"}"
             : strstr(url, "debrid-link") ? "{\"success\":false,\"error\":\"badToken\"}" : "{\"error\":\"bad_token\",\"error_code\":8}");
  }
  else if (sv.junk) snprintf(a, sizeof a, "%s", sv.junk == 1 ? "<html>busy</html>" : sv.junk == 2 ? "[]" : "{\"data\":{\"torrent_id\":\"x\"},\"id\":7}");
  else if (strstr(url, "/createtorrent")) { sv.adds++; CHECK(strstr(body, "btih:" H) && strstr(body, "form-data; name=\"magnet\""), "body: %s", body); CHECK(rq->body_len == strlen(body), "length");
    CHECK(!strstr(body, "add_only_if_cached") == !sv.bare, "only if it's ready: %s", body);
    if (sv.bare && sv.ready > 1) { st = 400; snprintf(a, sizeof a, "{\"success\":false,\"error\":\"SOMETHING\",\"detail\":\"Not there\",\"data\":null}"); }
    else if (sv.deny) { st = 400; snprintf(a, sizeof a, "{\"success\":false,\"detail\":\"Too many active torrents\",\"data\":null}"); } else snprintf(a, sizeof a, "{\"success\":true,\"data\":{\"torrent_id\":77}}"); }
  else if (strstr(url, "/mylist?id=77")) { sv.polls++; const int r = sv.polls >= sv.ready;
    char part[12]; snprintf(part, sizeof part, "%.2f", sv.stuck || sv.polls > 42 ? 0.42 : sv.polls / 100.0);
    snprintf(a, sizeof a, "{\"success\":true,\"data\":{\"id\":77,\"progress\":%s,\"download_finished\":%s,%s\"files\":%s", r ? "1" : part, r ? "true" : "false",
      !sv.more ? "" : r ? sv.polls < sv.ready + 3 ? "\"download_present\":false," : "\"download_present\":true,\"download_state\":\"cached\"," : sv.polls < 4 ? "\"download_state\":\"metaDL\",\"seeds\":0,\"eta\":0," : "\"download_state\":\"downloading\",\"seeds\":12,\"download_speed\":5200000,\"eta\":95,", r ? "" : "null}}");
    if (r) snprintf(a + strlen(a), sizeof a - strlen(a), "[{\"id\":0,\"name\":\"x/readme.txt\",\"size\":10},{\"id\":3,\"name\":\"x/Copper Sky - 01.mkv\",\"size\":500000000},{\"id\":4,\"name\":\"x/%s\",\"size\":400000000}]}}", f2); }
  else if (strstr(url, "/requestdl?")) { CHECK(strstr(url, TB) && strstr(url, "torrent_id=77&file_id=4"), "asked: %s", url); snprintf(a, sizeof a, "{\"success\":true,\"data\":\"https:\\/\\/store.example\\/f.mkv?t=1\"}"); }
  // AllDebrid: a torrent put in, how far it is, its files in their folders, the link made into an address
  else if (strstr(url, "/v4/magnet/upload")) { sv.adds++; CHECK(!strncmp(body, "magnets%5B%5D=magnet%3A%3Fxt%3Durn%3Abtih%3A" H, 44 + 40), "body: %s", body);
    snprintf(a, sizeof a, "{\"status\":\"success\",\"data\":{\"magnets\":[{\"magnet\":\"x\",\"hash\":\"" H "\",\"id\":3123456789,\"ready\":%s}]}}", sv.ready > 0 ? "false" : "true"); }
  else if (strstr(url, "/v4.1/magnet/status")) { sv.polls++; CHECK(!strcmp(body, "id=3123456789"), "body: %s", body); const int r = sv.polls >= sv.ready, part = r ? 100 : sv.stuck || sv.polls > 42 ? 42 : sv.polls;
    snprintf(a, sizeof a, sv.polls % 2 ? "{\"status\":\"success\",\"data\":{\"magnets\":[{\"id\":1,\"size\":1000,\"downloaded\":%d,\"statusCode\":%d}]}}" : "{\"status\":\"success\",\"data\":{\"magnets\":{\"id\":1,\"size\":1000,\"downloaded\":%d,\"statusCode\":%d}}}", part * 10, r ? 4 : 1); }
  else if (strstr(url, "/v4/magnet/files")) { CHECK(!strcmp(body, "id%5B%5D=3123456789"), "body: %s", body);
    snprintf(a, sizeof a, "{\"status\":\"success\",\"data\":{\"magnets\":[{\"id\":\"3123456789\",\"files\":[{\"n\":\"readme.txt\",\"s\":10,\"l\":\"https://x/1\"},{\"n\":\"Copper Sky\",\"e\":[{\"n\":\"Copper Sky - 01.mkv\",\"s\":50,\"l\":\"https://x/2\"},{\"n\":\"More\",\"e\":[{\"n\":\"%s\",\"s\":40,\"l\":\"https:\\/\\/alldebrid.com\\/f\\/ABC\"}]}]}]}]}}", f2); }
  else if (strstr(url, "/v4/link/unlock")) { CHECK(!strcmp(body, "link=https%3A%2F%2Falldebrid.com%2Ff%2FABC"), "body: %s", body); snprintf(a, sizeof a, "{\"status\":\"success\",\"data\":{\"link\":\"https://store.example/f.mkv\"}}"); }
  else if (strstr(url, "/v4/magnet/delete")) { sv.outs++; snprintf(a, sizeof a, "{\"status\":\"success\"}"); }
  // Premiumize: every file at once, of what it has; else a transfer, looked at till it's over
  else if (strstr(url, "/transfer/directdl")) { CHECK(!strncmp(body, "src=magnet%3A%3Fxt%3Durn%3Abtih%3A" H, 34 + 40), "body: %s", body);
    if (sv.polls < sv.ready) snprintf(a, sizeof a, "{\"status\":\"error\",\"message\":\"content not in cache\",\"code\":\"not_found\"}");
    else snprintf(a, sizeof a, "{\"status\":\"success\",\"content\":[{\"path\":\"x/Copper Sky - 01.mkv\",\"size\":50,\"link\":\"https://x/2\"},{\"path\":\"x/%s\",\"size\":40,\"link\":\"https:\\/\\/store.example\\/f.mkv\"}]}", f2); }
  else if (strstr(url, "/transfer/create")) { sv.adds++; snprintf(a, sizeof a, "{\"status\":\"success\",\"id\":\"P%d\",\"name\":\"x\"}", sv.adds); }
  else if (strstr(url, "/transfer/list")) { sv.polls++; const int r = sv.polls >= sv.ready;
    if (sv.gone) { sv.gone = 0; snprintf(a, sizeof a, "{\"status\":\"success\",\"transfers\":[]}"); }
    else snprintf(a, sizeof a, "{\"status\":\"success\",\"transfers\":[{\"id\":\"Q\",\"status\":\"error\"},{\"id\":\"P%d\",\"status\":\"%s\",\"progress\":%.2f}]}", sv.adds ? sv.adds : 1, r ? "finished" : "running", r ? 1 : sv.stuck || sv.polls > 42 ? 0.42 : sv.polls / 100.0); }
  else if (strstr(url, "/cache/check")) { CHECK(!strcmp(body, "items%5B%5D=" H "&items%5B%5D=ffffffffffffffffffffffffffffffffffffffff"), "body: %s", body); snprintf(a, sizeof a, "{\"status\":\"success\",\"response\":[true,false]}"); }
  // Debrid-Link: put in, then looked at; a file has its address in the list itself
  else if (strstr(url, "/seedbox/add")) {
    sv.adds++;
    CHECK(sv.bare ? !strcmp(body, "{\"url\":\"" H "\",\"async\":true}") : !strncmp(body, "{\"url\":\"magnet:?xt=urn:btih:" H, 28 + 40), "body: %s", body);
    if (sv.deny || (sv.bare && sv.ready > 1)) { st = 400; snprintf(a, sizeof a, "{\"success\":false,\"error\":\"%s\"}", sv.bare ? "notAddTorrent" : "alreadyThere"); }
    else snprintf(a, sizeof a, "{\"success\":true,\"value\":{\"id\":\"D-%d\",\"files\":[]}}", sv.adds);
  }
  else if (strstr(url, "/seedbox/list?perPage=")) snprintf(a, sizeof a, "{\"success\":true,\"value\":[{\"id\":\"other\",\"hashString\":\"ff\"}%s]}", sv.bare ? "" : ",{\"id\":\"D-9\",\"hashString\":\"0123456789ABCDEF0123456789abcdef01234567\"}");
  else if (strstr(url, "/seedbox/list?ids=D-")) {
    if (sv.gone) { sv.gone = 0; snprintf(a, sizeof a, "{\"success\":true,\"value\":[]}"); }
    else { sv.polls++; const int r = sv.polls >= sv.ready, part = r ? 100 : sv.stuck || sv.polls > 42 ? 42 : sv.polls;
      snprintf(a, sizeof a, "{\"success\":true,\"value\":[{\"id\":\"D-1\",\"downloadPercent\":%d,\"files\":[{\"name\":\"Copper Sky - 01.mkv\",\"size\":50,\"downloadUrl\":\"https://x/2\",\"downloadPercent\":%d},{\"name\":\"%s\",\"size\":40,\"downloadUrl\":\"https://store.example/f.mkv\",\"downloadPercent\":%d}]}]}", part, part, f2, part); }
  }
  else if (strstr(url, "/remove") || strstr(url, "/torrents/delete/")) { sv.outs++; CHECK(rq->method && !strcmp(rq->method, "DELETE"), "how: %s", url); snprintf(a, sizeof a, "{}"); }
  else if (strstr(url, "/checkcached")) snprintf(a, sizeof a, "{\"success\":true,\"data\":{\"" H "\":{\"name\":\"x\"}}}");
  else if (strstr(url, "/addMagnet")) { sv.adds++; sv.chosen = 0; CHECK(!strncmp(body, "magnet=magnet%3A%3Fxt%3Durn%3Abtih%3A" H, 37 + 40), "body: %s", body); st = 201; snprintf(a, sizeof a, "{\"id\":\"T%d\",\"uri\":\"x\"}", sv.adds); }
  else if (strstr(url, "/torrents/info/")) {
    if (sv.gone) { sv.gone = 0; st = 404; snprintf(a, sizeof a, "{\"error\":\"unknown_ressource\"}"); }
    else { sv.polls++; const int r = sv.polls >= sv.ready;
      snprintf(a, sizeof a, "{\"id\":\"T1\",\"status\":\"%s\",\"progress\":%d,\"files\":[{\"id\":1,\"path\":\"/x/Copper Sky - 01.mkv\",\"bytes\":5},{\"id\":2,\"path\":\"/x/%s\",\"bytes\":4}],\"links\":[%s]}",
               !sv.chosen ? "waiting_files_selection" : r ? "downloaded" : sv.more && sv.polls < 4 ? "magnet_conversion" : sv.more && sv.polls > sv.ready - 3 ? "uploading" : "downloading\",\"speed\":2500000,\"seeders\":\"x\",\"x\":\"", r ? 100 : sv.stuck || sv.polls > 42 ? 42 : sv.polls, f2, sv.chosen && r ? "\"https://real-debrid.com/d/ABC\"" : ""); } }
  else if (strstr(url, "/selectFiles/")) { sv.picks++; sv.chosen = 1; CHECK(!strcmp(body, "files=2"), "chosen: %s", body); st = 204; }
  else if (strstr(url, "/unrestrict/link")) { CHECK(!strcmp(body, "link=https%3A%2F%2Freal-debrid.com%2Fd%2FABC"), "body: %s", body); snprintf(a, sizeof a, "{\"download\":\"https://store.example/f.mkv\"}"); }
  else CHECK(0, "asked: %s", url);
  *n = strlen(a); *out = (uint8_t *)strdup(a);
  return st;
}
static int link_of(const char *key, int ep, char *url, const char **err) {
  char page[200]; *err = NULL;
  snprintf(page, sizeof page, "https://sukebei.nyaa.si/view/12#" H "/%d/Copper-Sky-episode-%d", ep, ep);
  return lv_debrid_link(NULL, key, page, url, 300, waits, NULL, err);
}
static void name_is(const char *t, const char *show, int a, int b) {
  char s[300]; int last = -1; const int e = lv_torrent_name(t, s, sizeof s, &last);
  CHECK(!strcmp(s, show) && e == a && (!a || last == b), "\"%s\": \"%s\", %d to %d", t, s, e, last);
}
int main(void) {
  // names
  name_is("[Group] - Copper Sky - S01E08 [1080p WEB-DL] [The Sky]", "Copper Sky", 8, 8);
  name_is("[Group] \u94dc / Copper Sky [08][1080P][x]", "\u94dc / Copper Sky", 8, 8);
  name_is("[Group] Copper Sky [1080p]", "Copper Sky", 0, 0);
  name_is("[030] Copper Sky (2011) [BDRemux + WEB-DL 1080p]", "Copper Sky", 0, 0);
  name_is("Copper Sky S02E03 SUBFRENCH 1080p WEB-DL AAC2.0 x264-Raws", "Copper Sky 2", 3, 3);
  name_is("[Group] Copper Sky - 01v2 (720p)", "Copper Sky", 1, 1);
  name_is("[Group] Copper Sky 1-4 [BD]", "Copper Sky", 1, 4);
  name_is("Copper Sky [01~02 END][720p]", "Copper Sky", 1, 2);
  name_is("Copper Sky 01 a 08 Sub espa\u00f1ol", "Copper Sky", 1, 8);
  name_is("Copper Sky 2 01 a 08", "Copper Sky 2", 1, 8);
  name_is("Copper Sky - 03 a tale", "Copper Sky", 3, 3);
  name_is("Copper Sky Episodes", "Copper Sky Episodes", 0, 0);
  name_is("Copper.Sky.Ep.2.mkv", "Copper Sky", 2, 2);
  name_is("Copper Sky 2 1080p", "Copper Sky 2", 0, 0);
  name_is("", "", 0, 0); name_is("[", "", 0, 0); name_is("[[(((", "", 0, 0);
  CHECK(lv_torrent_never("[x] Some Loli Thing") && lv_torrent_never("\u30ed\u30ea x") && lv_torrent_never("x Gakuen y") && !lv_torrent_never("Copper Sky - 01"), "what's never shown");
  // a file to measure its speed with: the nearest server's, else the first; nothing that isn't https, and no key sent
  { char f[300]; const char *e = NULL;
#define TRY(says_, st_) (sv.says = says_, sv.st = st_, lv_debrid_sample(NULL, DB_TORBOX, f, sizeof f, NULL, &e))
    CHECK(!TRY("{\"data\":[{\"url\":\"https://a.example/1\",\"closest\":false},{\"url\":\"https://b.example/2\",\"closest\":true},{\"url\":\"https://c.example/3\"}]}", 200) && !strcmp(f, "https://b.example/2"), "the nearest: %s", f);
    CHECK(!TRY("{\"data\":[{\"url\":\"http://a.example/1\",\"closest\":true},{\"url\":\"https://b.example/2\"},{\"url\":\"https://c.example/3\"}]}", 200) && !strcmp(f, "https://b.example/2"), "the first: %s", f);
    CHECK(TRY("{\"data\":[]}", 200) && TRY("{\"data\":null}", 200) && TRY("[]", 200) && TRY("<html>", 200) && TRY("{\"data\":[{\"url\":\"https://a.example/1\"}]}", 500) && !f[0], "something out of nothing: %s", f);
    sv.says = NULL;
    CHECK(!lv_debrid_sample(NULL, DB_REAL, f, sizeof f, NULL, &e) && !strncmp(f, "https://", 8) && lv_debrid_sample(NULL, DB_NONE, f, sizeof f, NULL, &e), "Real-Debrid's, nobody's");
#undef TRY
  }
  // the list
  const LvSite *s = NULL;
  for (int k = 0; k < LV_NBUILTIN; k++) if (LV_SITES[k].kind == BK_DEBRID) s = &LV_SITES[k];
  char u[600];
  lv_booru_url(s, "copper sky", LV_R_ALL, LV_SORT_LATEST, 1, u, sizeof u);
  CHECK(!strncmp(u, "https://sukebei.nyaa.si/?page=rss&c=1_1", 39) && strstr(u, "copper"), "url: %s", u);
#define ITEM(t, no, h, sd) "<item><title>" t "</title><guid isPermaLink=\"true\">https://sukebei.nyaa.si/view/" no "</guid><nyaa:seeders>" sd "</nyaa:seeders><nyaa:infoHash>" h "</nyaa:infoHash></item>"
  static const char L[] = "<rss><channel>" ITEM("[a] Copper Sky - 01 [2160p]", "1", H, "90") ITEM("[a] Copper Sky - 01 [1080p HEVC]", "2", H, "80") ITEM("[a] Copper Sky - 01 [1080p]", "3", "ABCDEF6789abcdef0123456789abcdef01234567", "7")
    ITEM("[b] Copper Sky 1-3 [720p]", "4", H, "0") ITEM("[a] Copper Sky Loli - 02", "5", H, "9") ITEM("[a] Copper Sky - 02", "6", "short", "9") ITEM("[a] Other Thing - 02", "7", H, "9") "<item><title>cut";
  int n = 0; LvPost *p = lv_booru_parse(s, L, strlen(L), LV_R_ALL, &n);
  int ep[40] = {0};
  CHECK(p && n == 7, "%d posts", n);
  n = lv_show_episodes("Copper Sky", NULL, p, n, ep);
  CHECK(n == 3 && ep[0] == 1 && ep[1] == 2 && ep[2] == 3, "%d episodes", n);
  CHECK(n && strstr(p[0].page, "/view/4#" H "/1/Copper-Sky"), "the first: %s", n ? p[0].page : ""); // (720p before the rest)
  CHECK(n && lv_post_is_video(&p[0]) && lv_site_episodes(s), "a video");
  // where a torrent truly comes from, in a line
  { char f[120], sm[24];
    CHECK(n && lv_torrent_from(p[0].page, p[0].from, f, sizeof f) && !strcmp(f, "sukebei.nyaa.si \u00b7 720p \u00b7 0 seeders"), "its torrent: %s", f);
    CHECK(lv_torrent_from("https://sukebei.nyaa.si/view/42#" H "/1/a", NULL, f, sizeof f) && !strcmp(f, "sukebei.nyaa.si \u00b7 torrent 42"), "only its page known: %s", f);
    CHECK(!lv_torrent_from("https://a.example/view/42", "x", f, sizeof f) && !f[0] && !lv_torrent_from(NULL, NULL, f, sizeof f) && !lv_torrent_from("", NULL, f, sizeof f), "no torrent: %s", f);
    CHECK(lv_torrent_from("https://sukebei.nyaa.si/view/42#" H, "Group \u00b7 1080p", sm, sizeof sm) && strlen(sm) == sizeof sm - 1, "cut short");
    static const struct { const char *t, *is; } T[] = {{"[Some Group] Copper Sky - 01 [1080p]", "Some Group \u00b7 1080p \u00b7 7 seeders"}, {"[1080p] Copper Sky", "1080p \u00b7 7 seeders"}, {"Copper Sky 2", "7 seeders"}, {"[030] Copper Sky 2160p", "4K \u00b7 7 seeders"},
                                                       {"[\u5b57\u5e55\u7ec4\u5b57\u5e55\u7ec4\u5b57\u5e55\u7ec4\u5b57\u5e55\u7ec4] Copper Sky", "\u5b57\u5e55\u7ec4\u5b57\u5e55\u7ec4\u5b57\u5e55 \u00b7 7 seeders"}};
    for (int k = 0; k < (int)(sizeof T / sizeof *T); k++) {
      char it[900]; int m = 0;
      snprintf(it, sizeof it, "<item><title>%s</title><guid>https://sukebei.nyaa.si/view/1</guid><nyaa:seeders>7</nyaa:seeders><nyaa:infoHash>" H "</nyaa:infoHash></item>", T[k].t);
      LvPost *q = lv_booru_parse(s, it, strlen(it), LV_R_ALL, &m);
      CHECK(m && q[0].from && !strcmp(q[0].from, T[k].is), "%s: %s", T[k].t, m ? q[0].from : "");
      lv_posts_free(q, m);
    } }
  lv_posts_free(p, n);
  // which torrents, and which first
  { static const char T[] = "<rss><channel>"
#define IT(t, no, sd, mb) "<item><title>" t "</title><guid>https://sukebei.nyaa.si/view/" no "</guid><nyaa:seeders>" sd "</nyaa:seeders><nyaa:infoHash>" H "</nyaa:infoHash><nyaa:size>" mb "</nyaa:size></item>"
      IT("[a] Copper Sky - 01 [2160p]", "1", "5", "9.5 GiB") IT("[a] Copper Sky - 01 [1080p HEVC] uncensored", "2", "80", "600 MiB") IT("[a] Copper Sky - 01 [1080p] eng", "3", "7", "1.5 GiB") IT("[b] Copper Sky 1-4 [720p]", "4", "3", "2 GiB")
      IT("[c] Copper Sky - 01 [480p] raw", "5", "300", "90 MiB") IT("[c] Copper Sky - 01", "6", "1", "250 MiB") IT("[c] Copper Sky Loli - 01 [720p] eng uncensored", "7", "999", "300 MiB");
#undef IT
    static const struct { LvTorrentWish w; const char *is; } Y[] = {
      {{0}, "456321"}, {{.heavy = 2}, "456231"}, {{.sort = LV_TS_QUALITY}, "134562"}, {{.sort = LV_TS_QUALITY, .heavy = 2}, "123456"}, {{.sort = LV_TS_QSIZE, .heavy = 2}, "132456"}, {{.sort = LV_TS_SEEDS, .heavy = 2}, "523146"}, {{.sort = LV_TS_SIZE, .heavy = 2}, "132465"},
      {{.sort = LV_TS_SMALL, .heavy = 2}, "564231"}, {{.sort = LV_TS_SMALL}, "564312"}, {{.no = LV_TQ_4K | LV_TQ_UNSAID}, "4532"}, {{.most_mb = 500}, "56"}, {{.most_mb = 512}, "456"}, {{.heavy = 1}, "45631"}, {{.uncut = 2}, "2"}, {{.uncut = 1}, "245631"}, {{.lang = 1}, "345621"}, {{.lang = 9}, "546321"},
      {{.no = LV_TQ_ALL}, ""}, {{.sort = 99, .lang = 99, .no = -32}, "456321"}};
    for (int k = 0; k < (int)(sizeof Y / sizeof *Y); k++) {
      char is[16] = ""; int m = 0; size_t o = 0;
      lv_torrent_wish(&Y[k].w);
      LvPost *q = lv_booru_parse(s, T, strlen(T), LV_R_ALL, &m);
      for (int i = 0; i < m && o < 12; i++) if (strstr(q[i].page, "/1/")) is[o++] = strstr(q[i].page, "/view/")[6];
      is[o] = 0;
      CHECK(!strcmp(is, Y[k].is), "wish %d: %s, not %s", k, is, Y[k].is);
      lv_posts_free(q, m);
    }
    lv_torrent_wish(&(LvTorrentWish){0});
    CHECK(!strcmp(lv_torrent_lang(1), "English") && !lv_torrent_lang(-1) && !lv_torrent_lang(10) && lv_torrent_lang(9), "languages");
    }
  // which file
  { const char *f[] = {"a/NCOP 1.mkv", "a/Copper Sky - 01.mkv", "a/Copper Sky - 02.mkv", "a/x.txt"}; const double z[] = {9, 5, 4, 99};
    CHECK(lv_debrid_pick(f, z, 4, 2) == 2 && lv_debrid_pick(f, z, 4, 1) == 1 && lv_debrid_pick(f, z, 4, 3) == -1 && lv_debrid_pick(f, z, 4, 0) == 1 && lv_debrid_pick(f + 3, z, 1, 1) == -1, "the file"); }
  // the keys
  CHECK(lv_debrid_svc(TB) == DB_TORBOX && lv_debrid_svc(RD) == DB_REAL && !lv_debrid_svc("") && !lv_debrid_svc("hello") && !lv_debrid_svc("1 2"), "keys");
  for (int k = 0; k < 5; k++) { CHECK(lv_debrid_svc(KEYS[k]) == k + 1, "%s: %d", KEYS[k], lv_debrid_svc(KEYS[k])); char t[120]; snprintf(t, sizeof t, "%s:%s", lv_debrid_tag(k + 1), bare(KEYS[k])); CHECK(lv_debrid_svc(t) == k + 1, "%s", t); }
  CHECK(!lv_debrid_svc("ad:") && !lv_debrid_svc("ad:ab c") && !lv_debrid_svc("tb:abcDEF123456abcDEF12") && !lv_debrid_svc("zz:abcDEF123456abcDEF12") && !lv_debrid_name(DB_N)[0] && !lv_debrid_name(-1)[0], "whose");
  CHECK(!lv_debrid_fits(DB_ALL, "abc\r\nHost: x12345") && !lv_debrid_fits(DB_LINK, "abcdefghijklmnop\"") && !lv_debrid_fits(DB_NONE, RD), "nothing but letters");
  // both services: ready at once; after a while; not yet; the key refused; nothing sensible answered
  char url[300]; const char *err; signed char has[2];
  const char both[2][41] = {H, "ffffffffffffffffffffffffffffffffffffffff"};
  CHECK(lv_debrid_ready(NULL, TB, both, 2, has, NULL) == 0 && has[0] == 1 && !has[1], "ready"); CHECK(lv_debrid_ready(NULL, RD, both, 2, has, NULL) == -1 && !has[0], "it doesn't say");
  CHECK(lv_debrid_ready(NULL, PM, both, 2, has, NULL) == 0 && has[0] == 1 && !has[1], "Premiumize's"); CHECK(lv_debrid_ready(NULL, AD, both, 2, has, NULL) == -1 && lv_debrid_ready(NULL, DL, both, 2, has, NULL) == -1 && !has[0], "they don't say");
  for (int k = 0; k < 5; k++) {
    const char *key = KEYS[k];
    memset(&sv, 0, sizeof sv);
    CHECK(link_of(key, 2, url, &err) == 0 && !strncmp(url, "https://store.example/f.mkv", 27), "%d: %s (%s)", k, url, err ? err : "");
    const int adds = sv.adds; link_of(key, 2, url, &err); CHECK(k == 1 || k > 2 ? sv.adds == adds : 1, "%d: added twice", k); // (Real-Debrid makes a new entry each time)
    if (k == 1 || k == 4) { sv.gone = 1; CHECK(link_of(key, 2, url, &err) == 0 && sv.adds == adds + 1, "deleted since: %s", err ? err : ""); }
    memset(&sv, 0, sizeof sv); sv.chosen = 1; sv.ready = 3; CHECK(link_of(key, 2, url, &err) == 0, "%d: after a while: %s", k, err ? err : "");
    sv.polls = 0; sv.ready = 99; sv.chosen = sv.stuck = 1; CHECK(link_of(key, 2, url, &err) == -1 && !url[0] && strstr(err, "is fetching it (42 %)"), "%d: not yet: %s", k, err ? err : "");
    memset(&sv, 0, sizeof sv); sv.badkey = 1; CHECK(link_of(key, 2, url, &err) == -1 && strstr(err, "didn't take your key"), "%d: the key: %s", k, err ? err : "");
    for (int j = 1; j < 4; j++) { memset(&sv, 0, sizeof sv); sv.junk = j; CHECK(link_of(key, 5, url, &err) == -1 && !url[0], "%d: junk %d: %s", k, j, url); }
    memset(&sv, 0, sizeof sv); CHECK(link_of(key, 6, url, &err) == -1 && strstr(err, "isn't in"), "%d: no such episode: %s", k, err ? err : "");
    sv.file2 = "Copper Sky Loli - 07.mkv"; CHECK(link_of(key, 7, url, &err) == -2 && !url[0], "%d: never shown", k);
    // (only what's ready: that comes; what isn't, isn't waited for, nor left in the account)
    { LvDebridWait w = {.most = 600, .only = 1}; waits = &w;
      memset(had, 0, sizeof had);
      memset(&sv, 0, sizeof sv); sv.bare = 1; CHECK(link_of(key, 2, url, &err) == 0 && !sv.outs, "%d: ready: %s", k, err ? err : "");
      memset(had, 0, sizeof had);
      memset(&sv, 0, sizeof sv); sv.bare = 1; sv.ready = 99; naps = 0; CHECK(link_of(key, 2, url, &err) == -1 && strstr(err, "ready") && naps < 90, "%d: not ready: %d naps, %s", k, naps, err ? err : "");
      CHECK(sv.outs == (k == 1 || k == 2), "%d: %d taken out", k, sv.outs);
      memset(had, 0, sizeof had); waits = NULL; }
  }
  // waited for: as long as it gets further, or till it's enough; how much is there is told meanwhile
  for (int k = 0; k < 5; k++) {
    const char *key = KEYS[k];
    LvDebridWait w = {.most = 600}; waits = &w;
    memset(&sv, 0, sizeof sv); sv.chosen = 1; sv.ready = 40; naps = 0;
    CHECK(link_of(key, 8, url, &err) == -1 && strstr(err, "isn't in"), "%d", k); // (its files are known only then)
    sv.polls = 0; sv.chosen = 1; sv.file2 = "Copper Sky - 08.mkv"; naps = 0;
    CHECK(link_of(key, 8, url, &err) == 0 && w.stage == DW_OPEN && w.percent == 100 && naps > 850 && naps < 1200, "%d: %s, %d %%, %d naps", k, err ? err : "", w.percent, naps);
    sv.polls = 0; sv.ready = 9999; sv.chosen = sv.stuck = 1; naps = 0;
    CHECK(link_of(key, 8, url, &err) == -1 && strstr(err, "(42 %)") && naps >= 600 && naps < 700, "%d: no further: %d naps, %s", k, naps, err ? err : "");
    w.most = 20; sv.stuck = 0; sv.polls = 0; naps = 0;
    CHECK(link_of(key, 8, url, &err) == -1 && naps >= 200 && naps < 240, "%d: enough: %d naps", k, naps);
    volatile int stop = 1; naps = 0;
    CHECK(lv_debrid_link(NULL, key, "https://x/view/1#" H "/8/a", url, sizeof url, &w, &stop, &err) == -1 && !naps && !w.stage, "%d: left", k);
    waits = NULL;
  }
  // somebody's looking on: it's waited for though it stands still, and through answers that don't come; how far it is is said all along
  for (int k = 0; k < 5; k++) {
    const char *key = KEYS[k];
    LvDebridWait w = {.most = 1800, .patient = 1}; waits = &w;
#define AFRESH(rd, m) (memset(&sv, 0, sizeof sv), memset(had, 0, sizeof had), sv.chosen = 1, sv.ready = (rd), sv.more = (m), naps = stages = left = 0, kbs = seeds = -1, quickest = 1 << 30)
    AFRESH(130, 0); // (42 of it there, then nothing for minutes)
    CHECK(link_of(key, 2, url, &err) == 0 && naps > 2500, "%d: it stood still for a while: %d naps, %s", k, naps, err ? err : "");
    CHECK(w.stage == DW_OPEN && (stages & 1 << DW_FETCH) && left > 60, "%d: stages %x, %d s left", k, stages, left);
    for (int m = 0; m < 3; m++) {
      AFRESH(40, 0); sv.lost = m == 2 ? 11 : 8; sv.lost_st = m ? m == 1 ? 503 : 429 : -1;
      CHECK(link_of(key, 2, url, &err) == 0 && (stages & 1 << 20) && !w.lost && w.stage == DW_OPEN, "%d: %d for a while: %s, stages %x", k, sv.lost_st, err ? err : "", stages);
    }
    AFRESH(40, 0); sv.lost = 100; sv.lost_st = 500;
    CHECK(link_of(key, 2, url, &err) == -1 && !w.stage && naps < 800, "%d: it isn't working at all: %d naps", k, naps);
    AFRESH(9999, 0); sv.stuck = 1; w.most = 200;
    CHECK(link_of(key, 2, url, &err) == -1 && naps >= 2000 && naps < 2100 && strstr(err, "Try again in a while"), "%d: enough: %d naps, %s", k, naps, err ? err : "");
    w.most = 1800;
    if (k < 2) {
      AFRESH(40, 1);
      CHECK(link_of(key, 2, url, &err) == 0 && (stages & 0x7e) == (1 << DW_FIND | 1 << DW_FETCH | 1 << DW_MOVE), "%d: %s, stages %x", k, err ? err : "", stages);
      if (!k) CHECK(kbs == 5200 && seeds == 12 && left == 95 && sv.polls == 43, "TorBox: %d KB/s, %d seeds, %d s, %d polls", kbs, seeds, left, sv.polls);
      else CHECK(kbs == 2500 && seeds == -1 && quickest < 200, "Real-Debrid: %d KB/s, %d seeds, %d s", kbs, seeds, quickest);
    }
    waits = NULL;
  }
  // what went wrong, in words
  { static const struct { const char *key; int st; const char *says, *err; } y[] = {
      {TB, 403, "{\"error\":\"PLAN_RESTRICTED_FEATURE\",\"detail\":\"x\"}", "TorBox: this takes a paid plan"}, {TB, 403, "{\"error\":\"BAD_TOKEN\"}", "TorBox didn't take your key"},
      {TB, 400, "{\"error\":\"MONTHLY_LIMIT\",\"detail\":\"x\"}", "TorBox: your plan's limit is used up for now"}, {TB, 429, "", "TorBox was asked too often: wait a minute"}, {TB, 502, "<html>", "TorBox isn't working right now"},
      {TB, 400, "{\"error\":\"LIMIT\",\"detail\":\"Some other thing\"}", "TorBox: Some other thing"},
      {RD, 403, "{\"error\":\"permission_denied\",\"error_code\":9}", "Real-Debrid: this takes a paid plan"}, {RD, 403, "{\"error\":\"infringing_file\",\"error_code\":35}", "Real-Debrid won't fetch this torrent"},
      {AD, 200, "{\"status\":\"error\",\"error\":{\"code\":\"MAGNET_NO_SERVER\",\"message\":\"x\"}}", "AllDebrid doesn't allow this network"}, {AD, 200, "{\"status\":\"success\",\"data\":{\"magnets\":[{\"error\":{\"code\":\"MAGNET_MUST_BE_PREMIUM\"}}]}}", "AllDebrid: this takes a paid plan"},
      {AD, 200, "{\"status\":\"success\",\"data\":{\"magnets\":[{\"error\":{\"code\":\"SOME\",\"message\":\"Some thing\"}}]}}", "AllDebrid: Some thing"}, {PM, 200, "{\"status\":\"error\",\"code\":\"account_limit_reached\",\"message\":\"x\"}", "Premiumize: your plan's limit is used up for now"},
      {PM, 500, "", "Premiumize isn't working right now"}, {DL, 400, "{\"success\":false,\"error\":\"maxTransfer\"}", "Debrid-Link is already fetching as much as your plan allows"}, {DL, 400, "{\"success\":false,\"error\":\"floodDetected\"}", "Debrid-Link was asked too often: wait a minute"},
      {RD, 401, "{\"error\":\"bad_token\",\"error_code\":8}", "Real-Debrid didn't take your key"}, {RD, 400, "{\"error\":\"some_thing\",\"error_code\":2}", "Real-Debrid: some thing"}, {RD, 418, "", "Real-Debrid answered 418"}};
    for (size_t k = 0; k < sizeof y / sizeof *y; k++) { memset(&sv, 0, sizeof sv); sv.st = y[k].st; sv.says = y[k].says; CHECK(link_of(y[k].key, 9, url, &err) == -1 && err && !strcmp(err, y[k].err), "%d: '%s', not '%s'", (int)k, err ? err : "", y[k].err); }
  }
  // the account
  { static const struct { const char *key; int st; const char *says; int r, state; const char *plan; long long until; } y[] = {
      {TB, 200, "{\"success\":true,\"data\":{\"plan\":2,\"premium_expires_at\":\"2027-03-01T00:00:00Z\"}}", 0, DA_GOOD, "Pro", 1803859200}, {TB, 200, "{\"data\":{\"plan\":0,\"premium_expires_at\":null}}", 0, DA_UNPAID, "Free", 0},
      {TB, 200, "{\"data\":{\"plan\":9}}", 0, DA_GOOD, "", 0}, {TB, 401, "{\"error\":\"BAD_TOKEN\"}", 0, DA_REFUSED, "", 0}, {TB, 403, "{\"error\":\"PLAN_RESTRICTED_FEATURE\"}", 0, DA_UNPAID, "", 0},
      {TB, 403, "{\"error\":\"AUTH_ERROR\"}", -1, 0, "", 0}, {TB, 503, "", -1, 0, "", 0}, {TB, 200, "<html>", -1, 0, "", 0}, {TB, 200, "{\"data\":null}", -1, 0, "", 0}, {TB, -1, "", -1, 0, "", 0},
      {RD, 200, "{\"type\":\"premium\",\"premium\":99,\"expiration\":\"2032-02-29T04:42:42.000Z\"}", 0, DA_GOOD, "Premium", 1961642562}, {RD, 200, "{\"type\":\"free\",\"expiration\":\"x\"}", 0, DA_UNPAID, "Free", 0},
      {RD, 401, "{\"error_code\":8}", 0, DA_REFUSED, "", 0}, {RD, 403, "{\"error_code\":14}", 0, DA_REFUSED, "", 0}, {RD, 500, "", -1, 0, "", 0}, {"nonsense", 200, "{}", -1, 0, "", 0},
      {AD, 200, "{\"status\":\"success\",\"data\":{\"user\":{\"username\":\"x\",\"isPremium\":true,\"isTrial\":false,\"premiumUntil\":\"1803859200\"}}}", 0, DA_GOOD, "Premium", 1803859200}, {AD, 200, "{\"data\":{\"user\":{\"isPremium\":false,\"isTrial\":true,\"premiumUntil\":0}}}", 0, DA_GOOD, "Trial", 0},
      {AD, 200, "{\"data\":{\"user\":{\"isPremium\":false,\"isTrial\":false,\"premiumUntil\":0}}}", 0, DA_UNPAID, "Free", 0}, {AD, 401, "{\"status\":\"error\",\"error\":{\"code\":\"AUTH_BAD_APIKEY\"}}", 0, DA_REFUSED, "", 0}, {AD, 200, "{\"data\":{}}", -1, 0, "", 0},
      {PM, 200, "{\"status\":\"success\",\"premium_until\":1803859200,\"limit_used\":0.4}", 0, DA_GOOD, "Premium", 1803859200}, {PM, 200, "{\"status\":\"success\",\"premium_until\":null}", 0, DA_UNPAID, "Free", 0},
      {PM, 200, "{\"status\":\"error\",\"code\":\"authentication_failed\"}", 0, DA_REFUSED, "", 0}, {PM, 200, "{\"status\":\"error\",\"code\":\"rate_limit_reached\"}", -1, 0, "", 0},
      {DL, 200, "{\"success\":true,\"value\":{\"accountType\":2,\"premiumLeft\":0}}", 0, DA_GOOD, "Lifetime", 0}, {DL, 200, "{\"success\":true,\"value\":{\"accountType\":0}}", 0, DA_UNPAID, "Free", 0}, {DL, 401, "{\"success\":false,\"error\":\"badToken\"}", 0, DA_REFUSED, "", 0}};
    for (size_t k = 0; k < sizeof y / sizeof *y; k++) {
      LvDebridAcct a; memset(&sv, 0, sizeof sv); sv.st = y[k].st; sv.says = y[k].says;
      const int r = lv_debrid_account(NULL, y[k].key, &a, NULL, &err);
      CHECK(r == y[k].r && a.state == y[k].state && !strcmp(a.plan, y[k].plan) && a.until == y[k].until, "%d: %d, %d, '%s', %lld", (int)k, r, a.state, a.plan, a.until);
    }
    memset(&sv, 0, sizeof sv);
    CHECK(lv_debrid_days(1803859200, 1803859200 - 86400 * 65 - 5) == 65 && !lv_debrid_days(5, 9) && !lv_debrid_days(0, 9), "days"); }
  sv.deny = 1; CHECK(link_of(TB, 2, url, &err) == -1 && !strcmp(err, "TorBox: Too many active torrents"), "%s", err);
  CHECK(link_of("", 2, url, &err) == -1 && link_of("nonsense", 2, url, &err) == -1, "no key");
  CHECK(lv_debrid_link(NULL, TB, "https://x/1#12/2/a", url, sizeof url, NULL, NULL, &err) == -1 && lv_debrid_link(NULL, TB, "", url, sizeof url, NULL, NULL, &err) == -1, "no torrent");
  printf(fails ? "%d FAILED\n" : "debrid: all passed\n", fails);
  return fails != 0;
}
