#define _GNU_SOURCE
#include "debrid.h"
#include "booru.h"
#include "json.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#ifndef LV_TORBOX
#define LV_TORBOX "https://api.torbox.app/v1/api/torrents"
#endif
#ifndef LV_REALDEBRID
#define LV_REALDEBRID "https://api.real-debrid.com/rest/1.0"
#endif
// (files they have for trying out how fast they send: what's asked for is one's beginning)
#ifndef LV_TORBOX_FILES
#define LV_TORBOX_FILES "https://api.torbox.app/v1/api/speedtest?test_length=short"
#endif
#ifndef LV_REALDEBRID_FILE
#define LV_REALDEBRID_FILE "https://20.download.real-debrid.com/speedtest/testDefault.rar/0.5"
#endif
#ifndef LV_TORBOX_ME
#define LV_TORBOX_ME "https://api.torbox.app/v1/api/user/me"
#endif
#define FILES 200
#define STILL 60 // (s)

int lv_debrid_svc(const char *k) {
  const size_t n = strlen(k);
  if (n == 36 && k[8] == '-' && k[13] == '-' && k[18] == '-' && k[23] == '-' && strspn(k, "0123456789abcdefABCDEF-") == n) return DB_TORBOX;
  size_t a = 0;
  while (a < n && isalnum((unsigned char)k[a])) a++;
  return a == n && n >= 40 && n <= 80 ? DB_REAL : DB_NONE;
}
const char *lv_debrid_name(int svc) { return svc == DB_TORBOX ? "TorBox" : svc == DB_REAL ? "Real-Debrid" : ""; }

static int is_film(const char *s) {
  static const char *const E[] = {".mkv", ".mp4", ".webm", ".m4v", ".avi", ".mov", ".wmv", NULL};
  const char *d = strrchr(s, '.');
  for (int k = 0; d && E[k]; k++) if (!strcasecmp(d, E[k])) return 1;
  return 0;
}
static int is_extra(const char *s) {
  static const char *const X[] = {"ncop", "nced", "trailer", "sample", "preview", "creditless", "menu", NULL};
  const char *sl = strrchr(s, '/');
  for (int k = 0; X[k]; k++) if (strcasestr(sl ? sl : s, X[k])) return 1;
  return 0;
}
int lv_debrid_pick(const char *const *name, const double *size, int n, int ep) {
  int big = -1, films = 0, first = -1;
  double least = 0;
  char show[160];
  for (int k = 0; k < n; k++) {
    if (!is_film(name[k]) || is_extra(name[k])) continue;
    films++;
    if (big < 0 || size[k] > size[big]) big = k;
    const char *s = strrchr(name[k], '/');
    int last, e = lv_torrent_name(s ? s + 1 : name[k], show, sizeof show, &last);
    if (!e) e = lv_name_ep(show);
    if (ep && e == ep && size[k] > least) { least = size[k]; first = k; }
  }
  if (first >= 0) return first;
  return films == 1 || ep <= 1 ? big : -1; // (several, and none is that one: not another in its place)
}

// ---------- what the services are asked ----------
static int ask(LvHttp *h, const char *key, const char *url, const LvReq *more, const char *type, Json *j, uint8_t **b, volatile int *cancel, const char **err) {
  char auth[160], ty[120];
  const char *hd[3] = {auth, NULL, NULL};
  size_t n = 0;
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", key);
  if (type) { snprintf(ty, sizeof ty, "Content-Type: %s", type); hd[1] = ty; }
  LvReq rq = more ? *more : (LvReq){0};
  rq.headers = hd;
  memset(j, 0, sizeof *j);
  *b = NULL;
  const int st = lv_http_req(h, url, &rq, b, &n, 2u << 20, cancel, err);
  if (st > 0 && *b && n && json_parse(j, (const char *)*b, n) != 0) memset(j, 0, sizeof *j);
  return st;
}
static void done(Json *j, uint8_t **b) { if (j->t) json_free(j); memset(j, 0, sizeof *j); free(*b); *b = NULL; }
static int failed(LvHttp *h, const char **err, const char *fmt, const char *who, const char *what) {
  char *w = lv_http_why(h);
  snprintf(w, LV_WHY, fmt, who, what);
  *err = w;
  return -1;
}
// What went wrong, in words. Real-Debrid gives a number with it, TorBox a name (their API's own documentation)
static int refused(LvHttp *h, int svc, int st, const Json *j, const char **err) {
  static const struct { const char *what, *name; signed char no[4]; } W[] = {
    {"%s didn't take your key", " BAD_TOKEN NO_AUTH ", {8}}, {"%s: this takes a paid plan", " PLAN_RESTRICTED_FEATURE ", {9, 20}},
    {"%s: your account is locked", "", {14, 15}}, {"%s is already fetching as much as your plan allows", " ACTIVE_LIMIT ", {21}},
    {"%s: your plan's limit is used up for now", " MONTHLY_LIMIT COOLDOWN_LIMIT ", {18, 23, 36}}, {"%s doesn't allow this network", "", {22}},
    {"%s won't fetch this torrent", "", {28, 30, 35}}, {"%s: this torrent is too big", " DOWNLOAD_TOO_LARGE ", {29}},
    {"%s was asked too often: wait a minute", " RATE_LIMIT_EXCEEDED ", {5, 34}}, {"%s isn't working right now", " AUTH_UNAVAILABLE ", {17, 19, 25}}};
  char l[80] = "", name[44] = "";
  if (st < 0) return -1; // (no answer: err says why)
  const int no = j->t && svc == DB_REAL ? (int)json_gn(j, 0, "error_code") : 0;
  if (j->t && svc == DB_TORBOX) { char n[40]; json_gs(j, 0, "error", n, sizeof n); if (n[0]) snprintf(name, sizeof name, " %s ", n); }
  for (size_t k = 0; k < sizeof W / sizeof *W; k++) {
    int it = name[0] && strstr(W[k].name, name);
    for (int i = 0; i < 4; i++) it |= W[k].no[i] && no == W[k].no[i];
    if (it) return failed(h, err, W[k].what, lv_debrid_name(svc), "");
  }
  if (st == 401 || st == 403) return failed(h, err, W[0].what, lv_debrid_name(svc), "");
  if (st == 429) return failed(h, err, W[8].what, lv_debrid_name(svc), "");
  if (j->t && json_gs(j, 0, svc == DB_TORBOX ? "detail" : "error", l, sizeof l)[0]) { for (char *c = l; svc == DB_REAL && *c; c++) if (*c == '_') *c = ' '; return failed(h, err, "%s: %s", lv_debrid_name(svc), l); }
  if (st >= 500) return failed(h, err, W[9].what, lv_debrid_name(svc), "");
  snprintf(l, sizeof l, "answered %d", st);
  return failed(h, err, "%s %s", lv_debrid_name(svc), l);
}
static int nap(volatile int *cancel) { for (int k = 0; k < 10; k++) { if (cancel && *cancel) return 0; usleep(100000); } return 1; }
static int coming(LvHttp *h, int svc, int percent, const char **err) {
  char l[64];
  snprintf(l, sizeof l, "is fetching it (%d %%). Try again in a while", percent);
  return failed(h, err, "%s %s", lv_debrid_name(svc), l);
}
// (it isn't there yet, for the t-th time: a moment's rest, or 0: enough of that. few: the times it's asked when nobody waits for it)
typedef struct { int part, since, all; } Wait;
static int rest(LvDebridWait *w, Wait *t, int nth, int few, int percent, volatile int *cancel) {
  const int part = percent < 0 ? 0 : percent > 100 ? 100 : percent, secs = nth < 8 ? 1 : 3;
  if (part > t->part) t->since = 0;
  if (part > t->part || !nth) t->part = part;
  if (!w) { if (nth >= few) return 0; }
  else { w->percent = part; w->fetching = 1; if (t->all >= w->most || t->since >= STILL) return 0; }
  for (int k = 0; k < secs; k++) if (!nap(cancel)) return 0;
  t->all += secs; t->since += secs;
  return 1;
}
// (the files in the list at `list`, the one with that episode: its own number in *id. -1: none; -2: not to be shown)
static int choose(const Json *j, int list, const char *nkey, const char *skey, int ep, long *id) {
  char (*nm)[300] = calloc(FILES, sizeof *nm);
  const char *np[FILES]; double sz[FILES]; long ids[FILES];
  int n = 0, r = -1;
  if (!nm) return -1;
  for (int k = json_at(j, list, 0); k >= 0 && n < FILES; k = json_next(j, list, k)) {
    json_gs(j, k, nkey, nm[n], sizeof *nm);
    np[n] = nm[n]; sz[n] = json_gn(j, k, skey); ids[n] = (long)json_gn(j, k, "id");
    n++;
  }
  const int at = lv_debrid_pick(np, sz, n, ep);
  if (at >= 0) { *id = ids[at]; r = lv_torrent_never(nm[at]) ? -2 : 0; }
  free(nm);
  return r;
}
static void magnet(const char *hash, char *out, size_t cap) {
  snprintf(out, cap, "magnet:?xt=urn:btih:%s&tr=http%%3A%%2F%%2Fsukebei.tracker.wf%%3A8888%%2Fannounce&tr=udp%%3A%%2F%%2Fopen.stealth.si%%3A80%%2Fannounce", hash);
}
static int from_torbox(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  static const char LINE[] = "lvform7d1b0c";
  char u[400], m[300], body[700];
  Json j; uint8_t *b;
  magnet(hash, m, sizeof m);
  const int bn = snprintf(body, sizeof body, "--%s\r\nContent-Disposition: form-data; name=\"magnet\"\r\n\r\n%s\r\n--%s\r\nContent-Disposition: form-data; name=\"allow_zip\"\r\n\r\nfalse\r\n--%s--\r\n", LINE, m, LINE, LINE);
  const LvReq rq = {.body = body, .body_len = (size_t)bn};
  snprintf(u, sizeof u, "multipart/form-data; boundary=%s", LINE);
  int st = ask(h, key, LV_TORBOX "/createtorrent", &rq, u, &j, &b, cancel, err);
  const long id = j.t ? (long)json_gn(&j, json_get(&j, 0, "data"), "torrent_id") : 0;
  if (id <= 0) { const int r = refused(h, DB_TORBOX, st, &j, err); done(&j, &b); return r; }
  done(&j, &b);
  long file = -1;
  Wait wait = {0};
  for (int t = 0, r = -1; file < 0; t++) {
    snprintf(u, sizeof u, LV_TORBOX "/mylist?id=%ld&bypass_cache=true", id);
    st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err);
    const int d = j.t ? json_get(&j, 0, "data") : -1;
    if (st != 200 || d < 0) { r = refused(h, DB_TORBOX, st, &j, err); done(&j, &b); return r; }
    const int there = json_get(&j, d, "download_finished"), files = json_get(&j, d, "files"), part = (int)(json_gn(&j, d, "progress") * 100);
    if (there >= 0 && j.t[there].type == J_TRUE && files >= 0 && j.t[files].type == J_ARR && j.t[files].size) {
      r = choose(&j, files, "name", "size", ep, &file);
      done(&j, &b);
      if (r == -2) { failed(h, err, "%s%s", "Not shown (its tags)", ""); return -2; }
      if (r) return failed(h, err, "%s%s", "That episode isn't in the torrent", "");
      break;
    }
    done(&j, &b);
    if (!rest(w, &wait, t, 5, part, cancel)) return coming(h, DB_TORBOX, wait.part, err);
  }
  snprintf(u, sizeof u, LV_TORBOX "/requestdl?token=%s&torrent_id=%ld&file_id=%ld", key, id, file);
  st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err);
  if (st == 200 && j.t) json_gs(&j, 0, "data", url, cap);
  const int ok = st == 200 && !strncmp(url, "http", 4), r = ok ? 0 : refused(h, DB_TORBOX, st, &j, err);
  if (!ok) url[0] = 0;
  done(&j, &b);
  return r;
}

// (Real-Debrid keeps a new entry each time it's given a torrent: the same one again while the app runs)
static struct { char hash[41], id[40]; int ep; } had[16];
static int had_at;
static pthread_mutex_t hadmx = PTHREAD_MUTEX_INITIALIZER;
static void had_find(const char *hash, int ep, char *id, size_t cap) {
  id[0] = 0;
  pthread_mutex_lock(&hadmx);
  for (int k = 0; k < 16; k++) if (had[k].ep == ep && !strcmp(had[k].hash, hash)) snprintf(id, cap, "%s", had[k].id);
  pthread_mutex_unlock(&hadmx);
}
static void had_keep(const char *hash, int ep, const char *id) {
  pthread_mutex_lock(&hadmx);
  int at = -1;
  for (int k = 0; k < 16; k++) if (had[k].ep == ep && !strcmp(had[k].hash, hash)) at = k;
  if (at < 0) { at = had_at; had_at = (had_at + 1) % 16; }
  snprintf(had[at].hash, sizeof had[at].hash, "%s", hash); snprintf(had[at].id, sizeof had[at].id, "%s", id); had[at].ep = ep;
  pthread_mutex_unlock(&hadmx);
}
static void form(const char *name, const char *v, char *out, size_t cap) {
  size_t o = (size_t)snprintf(out, cap, "%s=", name);
  for (; *v && o + 4 < cap; v++) if (isalnum((unsigned char)*v) || strchr("-._~", *v)) out[o++] = *v; else o += (size_t)snprintf(out + o, cap - o, "%%%02X", (unsigned char)*v);
  out[o] = 0;
}
static int from_real(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  static const char FORM[] = "application/x-www-form-urlencoded";
  char u[300], m[400], body[1600], id[40], link[700] = "", state[40];
  Json j; uint8_t *b;
  int st;
  Wait wait = {0};
  had_find(hash, ep, id, sizeof id);
  for (int t = 0, chosen = 0; !link[0]; t++) {
    if (!id[0]) {
      magnet(hash, m, sizeof m); form("magnet", m, body, sizeof body);
      const LvReq rq = {.body = body, .body_len = strlen(body)};
      st = ask(h, key, LV_REALDEBRID "/torrents/addMagnet", &rq, FORM, &j, &b, cancel, err);
      if (j.t) json_gs(&j, 0, "id", id, sizeof id);
      if (!id[0] || strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != strlen(id)) { const int r = refused(h, DB_REAL, st, &j, err); done(&j, &b); return r; }
      done(&j, &b);
      had_keep(hash, ep, id);
    }
    snprintf(u, sizeof u, LV_REALDEBRID "/torrents/info/%s", id);
    st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err);
    if (st == 404 && !t) { done(&j, &b); id[0] = 0; continue; } // (deleted from the account since)
    if (st != 200 || !j.t) { const int r = refused(h, DB_REAL, st, &j, err); done(&j, &b); return r; }
    json_gs(&j, 0, "status", state, sizeof state);
    const int part = (int)json_gn(&j, 0, "progress");
    if (!strcmp(state, "waiting_files_selection") && !chosen) {
      long file = -1;
      const int r = choose(&j, json_get(&j, 0, "files"), "path", "bytes", ep, &file);
      done(&j, &b);
      if (r == -2) { failed(h, err, "%s%s", "Not shown (its tags)", ""); return -2; }
      if (r) return failed(h, err, "%s%s", "That episode isn't in the torrent", "");
      snprintf(u, sizeof u, LV_REALDEBRID "/torrents/selectFiles/%s", id);
      const int bn = snprintf(body, sizeof body, "files=%ld", file);
      const LvReq rq = {.body = body, .body_len = (size_t)bn};
      st = ask(h, key, u, &rq, FORM, &j, &b, cancel, err);
      if (st != 204 && st != 202 && st != 200) { const int q = refused(h, DB_REAL, st, &j, err); done(&j, &b); return q; }
      done(&j, &b);
      chosen = 1;
      continue;
    }
    if (!strcmp(state, "downloaded")) { const int l = json_get(&j, 0, "links"); json_str(&j, l >= 0 ? json_at(&j, l, 0) : -1, link, sizeof link); }
    const int bad = strstr(state, "error") || !strcmp(state, "dead") || !strcmp(state, "virus");
    done(&j, &b);
    if (link[0]) break;
    if (bad) return failed(h, err, "%s can't get this torrent%s", lv_debrid_name(DB_REAL), "");
    if (!rest(w, &wait, t, 7, part, cancel)) return coming(h, DB_REAL, wait.part, err);
  }
  form("link", link, body, sizeof body);
  const LvReq rq = {.body = body, .body_len = strlen(body)};
  st = ask(h, key, LV_REALDEBRID "/unrestrict/link", &rq, FORM, &j, &b, cancel, err);
  if (st == 200 && j.t) json_gs(&j, 0, "download", url, cap);
  const int ok = st == 200 && !strncmp(url, "http", 4), r = ok ? 0 : refused(h, DB_REAL, st, &j, err);
  if (!ok) url[0] = 0;
  done(&j, &b);
  return r;
}
int lv_debrid_link(LvHttp *h, const char *key, const char *page, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  const char *f = strchr(page, '#');
  char hash[41];
  url[0] = 0;
  if (!f || strspn(f + 1, "0123456789abcdef") != 40 || f[41] != '/') { *err = "Not a torrent"; return -1; }
  memcpy(hash, f + 1, 40); hash[40] = 0;
  const int ep = atoi(f + 42), svc = lv_debrid_svc(key);
  if (svc == DB_NONE) { *err = key[0] ? "That's no TorBox or Real-Debrid key" : "Needs your TorBox or Real-Debrid API key"; return -1; }
  const int r = svc == DB_TORBOX ? from_torbox(h, key, hash, ep, url, cap, w, cancel, err) : from_real(h, key, hash, ep, url, cap, w, cancel, err);
  if (w) w->fetching = 0;
  return r;
}

// ---------- the account ----------
// ("2027-03-01T00:00:00Z" in seconds since 1970; 0: not a time)
static long long when(const char *t) {
  int y, m, d, h = 0, mi = 0, s = 0;
  if (sscanf(t, "%d-%d-%dT%d:%d:%d", &y, &m, &d, &h, &mi, &s) < 3 || y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  y -= m < 3;
  const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return ((long long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600 + mi * 60 + s;
}
int lv_debrid_days(long long until, long long now) { return until <= now ? 0 : (int)((until - now) / 86400); }
int lv_debrid_account(LvHttp *h, const char *key, LvDebridAcct *a, volatile int *cancel, const char **err) {
  static const char *const PLAN[] = {"Free", "Essential", "Pro", "Standard"}; // (TorBox's, by their numbers)
  const int svc = lv_debrid_svc(key);
  Json j; uint8_t *b;
  char t[40];
  memset(a, 0, sizeof *a);
  if (svc == DB_NONE) { *err = "That's no TorBox or Real-Debrid key"; return -1; }
  const int st = ask(h, key, svc == DB_TORBOX ? LV_TORBOX_ME : LV_REALDEBRID "/user", NULL, NULL, &j, &b, cancel, err);
  int r = 0;
  if (st == 200 && j.t && svc == DB_TORBOX && json_get(&j, json_get(&j, 0, "data"), "plan") >= 0) {
    const int d = json_get(&j, 0, "data"), plan = (int)json_gn(&j, d, "plan");
    a->state = plan > 0 ? DA_GOOD : DA_UNPAID;
    if (plan >= 0 && plan < 4) snprintf(a->plan, sizeof a->plan, "%s", PLAN[plan]);
    a->until = plan > 0 ? when(json_gs(&j, d, "premium_expires_at", t, sizeof t)) : 0;
  } else if (st == 200 && j.t && svc == DB_REAL && json_gs(&j, 0, "type", t, sizeof t)[0]) {
    a->state = !strcmp(t, "premium") ? DA_GOOD : DA_UNPAID;
    snprintf(a->plan, sizeof a->plan, "%s", a->state == DA_GOOD ? "Premium" : "Free");
    a->until = a->state == DA_GOOD ? when(json_gs(&j, 0, "expiration", t, sizeof t)) : 0;
  } else if (st == 403 && j.t && svc == DB_TORBOX && !strcmp(json_gs(&j, 0, "error", t, sizeof t), "PLAN_RESTRICTED_FEATURE")) a->state = DA_UNPAID;
  else if (st == 403 && j.t && svc == DB_TORBOX && !strcmp(t, "AUTH_ERROR")) r = refused(h, svc, 503, &(Json){0}, err); // (it couldn't look at it: not the key's fault)
  else if (st == 401 || st == 403) a->state = DA_REFUSED;
  else r = refused(h, svc, st, &j, err);
  done(&j, &b);
  return r;
}
int lv_debrid_sample(LvHttp *h, int svc, char *url, size_t cap, volatile int *cancel, const char **err) {
  url[0] = 0;
  if (svc == DB_REAL) snprintf(url, cap, "%s", LV_REALDEBRID_FILE);
  if (svc != DB_TORBOX) return url[0] ? 0 : -1;
  Json j = {0}; uint8_t *b = NULL; size_t n = 0;
  const LvReq rq = {0}; // (no key: it's for anyone)
  const int st = lv_http_req(h, LV_TORBOX_FILES, &rq, &b, &n, 1u << 20, cancel, err);
  if (st == 200 && b && n && json_parse(&j, (const char *)b, n) != 0) memset(&j, 0, sizeof j);
  const int d = st == 200 && j.t ? json_get(&j, 0, "data") : -1;
  for (int k = 0; d >= 0 && j.t[d].type == J_ARR && k < j.t[d].size; k++) { // (the nearest of its servers; else the first)
    char u[300];
    const int e = json_at(&j, d, k), c = json_get(&j, e, "closest"), near_ = c >= 0 && j.t[c].type == J_TRUE;
    if (strncmp(json_gs(&j, e, "url", u, sizeof u), "https://", 8) || (url[0] && !near_)) continue;
    snprintf(url, cap, "%s", u);
    if (near_) break;
  }
  done(&j, &b);
  return url[0] ? 0 : -1;
}
int lv_debrid_ready(LvHttp *h, const char *key, const char (*hash)[41], int n, signed char *has, volatile int *cancel) {
  memset(has, 0, (size_t)n);
  if (lv_debrid_svc(key) != DB_TORBOX || n <= 0) return -1;
  if (n > 90) n = 90;
  const size_t room = (size_t)n * 44 + 32;
  char *body = malloc(room);
  if (!body) return -1;
  size_t o = (size_t)snprintf(body, room, "{\"hashes\":[");
  for (int k = 0; k < n; k++) o += (size_t)snprintf(body + o, room - o, "%s\"%s\"", k ? "," : "", hash[k]);
  o += (size_t)snprintf(body + o, room - o, "]}");
  const LvReq rq = {.body = body, .body_len = o};
  Json j; uint8_t *b; const char *err = NULL;
  const int st = ask(h, key, LV_TORBOX "/checkcached?format=object", &rq, "application/json", &j, &b, cancel, &err);
  const int d = st == 200 && j.t ? json_get(&j, 0, "data") : -1;
  for (int k = 0; d >= 0 && j.t[d].type == J_OBJ && k < n; k++) has[k] = json_get(&j, d, hash[k]) >= 0;
  done(&j, &b);
  free(body);
  return d >= 0 ? 0 : -1;
}
