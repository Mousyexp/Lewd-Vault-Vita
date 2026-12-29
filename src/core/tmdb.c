#include "tmdb.h"
#include "booru.h"
#include "json.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LV_TMDB_API
#define LV_TMDB_API "https://api.themoviedb.org/3/"
#endif
#ifndef LV_TMDB_PICS
#define LV_TMDB_PICS "https://image.tmdb.org/t/p/w500"
#endif

int lv_tmdb_fits(const char *k) {
  const size_t n = strlen(k);
  if (n == 32 && strspn(k, "0123456789abcdefABCDEF") == n) return 1;
  int dots = 0;
  for (size_t a = 0; a < n; a++) { if (k[a] == '.') dots++; else if (!isalnum((unsigned char)k[a]) && k[a] != '-' && k[a] != '_') return 0; }
  return n > 60 && n < LV_TMDB_KEY && dots == 2 && !strncmp(k, "eyJ", 3) ? 2 : 0;
}
static size_t name_at(const char *of, int nth, const char **at) { // (the nth of the names, how long it is)
  const char *p = strncmp(of, LV_TMDB, strlen(LV_TMDB)) ? NULL : strchr(of, '|');
  while (p && nth-- > 0) p = strchr(p + 1, '|');
  if (!p) return 0;
  *at = p + 1;
  return strcspn(p + 1, "|");
}
int lv_tmdb_search(const char *of, int nth, char *path, size_t cap) {
  const char *s;
  const size_t n = nth < 2 ? name_at(of, nth, &s) : 0;
  if (!n) return 0;
  size_t o = (size_t)snprintf(path, cap, "search/multi?include_adult=true&query=");
  if (o >= cap) return 0;
  for (size_t k = 0; k < n; k++) {
    if (o + 4 >= cap) return 0;
    if (isalnum((unsigned char)s[k]) || strchr("-._~", s[k])) path[o++] = s[k]; else o += (size_t)snprintf(path + o, cap - o, "%%%02X", (unsigned char)s[k]);
  }
  path[o] = 0;
  return 1;
}
// (two names are the same: by their letters and figures alone, whatever stands between)
static int same(const char *a, const char *b, size_t bn) {
  int some = 0;
  for (size_t k = 0; ; ) {
    while (*a && !isalnum((unsigned char)*a) && !(*a & 0x80)) a++;
    while (k < bn && !isalnum((unsigned char)b[k]) && !(b[k] & 0x80)) k++;
    if (!*a || k >= bn) return !*a && k >= bn && some > 1;
    if (tolower((unsigned char)*a) != tolower((unsigned char)b[k])) return 0;
    a++; k++; some++;
  }
}
int lv_tmdb_pick(const char *json, size_t n, const char *of, char *path, size_t cap) {
  Json j;
  int found = 0;
  const int year = strncmp(of, LV_TMDB, strlen(LV_TMDB)) ? 0 : atoi(of + strlen(LV_TMDB));
  if (json_parse(&j, json, n)) return 0;
  const int all = json_get(&j, 0, "results");
  for (int k = all >= 0 ? json_at(&j, all, 0) : -1; k >= 0 && !found; k = json_next(&j, all, k)) {
    char type[12], name[2][200], date[16];
    json_gs(&j, k, "media_type", type, sizeof type);
    const int film = !strcmp(type, "movie");
    if (!film && strcmp(type, "tv")) continue;
    json_gs(&j, k, film ? "title" : "name", name[0], sizeof name[0]); json_gs(&j, k, film ? "original_title" : "original_name", name[1], sizeof name[1]);
    const int of_it = atoi(json_gs(&j, k, film ? "release_date" : "first_air_date", date, sizeof date)), genres = json_get(&j, k, "genre_ids");
    int drawn = 0, hit = 0;
    for (int g = genres >= 0 ? json_at(&j, genres, 0) : -1; g >= 0; g = json_next(&j, genres, g)) drawn |= json_num(&j, g) == 16; // (Animation)
    if (!drawn || (year && of_it && abs(year - of_it) > 1) || lv_torrent_never(name[0]) || lv_torrent_never(name[1])) continue;
    const char *s;
    size_t l;
    for (int i = 0; i < 12 && !hit && (l = name_at(of, i, &s)); i++) hit = same(name[0], s, l) || same(name[1], s, l);
    const double id = json_gn(&j, k, "id");
    if (hit && id >= 1) found = (size_t)snprintf(path, cap, "%s/%.0f/images?include_image_language=en,ja,null", type, id) < cap;
  }
  json_free(&j);
  return found;
}
int lv_tmdb_logo(const char *json, size_t n, char *url, size_t cap) {
  Json j;
  int best = 0;
  if (json_parse(&j, json, n)) return 0;
  const int all = json_get(&j, 0, "logos");
  for (int k = all >= 0 ? json_at(&j, all, 0) : -1; k >= 0; k = json_next(&j, all, k)) { // (of a language's, the first: the most liked)
    char f[120], l[8];
    json_gs(&j, k, "file_path", f, sizeof f); json_gs(&j, k, "iso_639_1", l, sizeof l);
    const size_t fn = strlen(f);
    if (fn < 6 || f[0] != '/' || strcmp(f + fn - 4, ".png") || strspn(f + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.") != fn - 1 || json_gn(&j, k, "width") < 100) continue;
    const int worth = !strcmp(l, "en") ? 3 : !strcmp(l, "ja") ? 1 : 2;
    if (worth > best && (size_t)snprintf(url, cap, LV_TMDB_PICS "%s", f) < cap) best = worth;
  }
  json_free(&j);
  if (!best && cap) url[0] = 0;
  return best > 0;
}
void lv_tmdb_url(const char *path, const char *key, char *url, size_t cap) {
  if (lv_tmdb_fits(key) == 1) snprintf(url, cap, LV_TMDB_API "%s%sapi_key=%s", path, strchr(path, '?') ? "&" : "?", key); else snprintf(url, cap, LV_TMDB_API "%s", path);
}
void lv_tmdb_auth(const char *key, char *header, size_t cap) { if (lv_tmdb_fits(key) == 2) snprintf(header, cap, "Authorization: Bearer %s", key); else if (cap) header[0] = 0; }
int lv_tmdb_check(LvHttp *h, const char *key, volatile int *cancel, const char **err) {
  char url[200], auth[LV_TMDB_KEY + 32];
  const char *hd[2] = {auth, NULL};
  uint8_t *b = NULL; size_t n = 0;
  if (!lv_tmdb_fits(key)) return 0;
  lv_tmdb_url("authentication", key, url, sizeof url); lv_tmdb_auth(key, auth, sizeof auth);
  const LvReq rq = {.headers = auth[0] ? hd : NULL};
  const int st = lv_http_req(h, url, &rq, &b, &n, 64u << 10, cancel, err);
  free(b);
  memset(url, 0, sizeof url); memset(auth, 0, sizeof auth);
  if (st == 200) return 1;
  if (st == 401) return 0;
  if (st > 0) *err = st == 429 ? "TMDB was asked too often: wait a minute" : "TMDB isn't working right now";
  return -1;
}
