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
#include <time.h>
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
#ifndef LV_ALLDEBRID
#define LV_ALLDEBRID "https://api.alldebrid.com"
#endif
#ifndef LV_PREMIUMIZE
#define LV_PREMIUMIZE "https://www.premiumize.me/api"
#endif
#ifndef LV_DEBRIDLINK
#define LV_DEBRIDLINK "https://debrid-link.com/api/v2"
#endif
#define FILES 200
#define STILL 60 // (s)

// (tag: how a key is kept, "ad:<key>". least, most: how long one is. There's a sixth way: an older version's, by its shape alone)
static const struct { const char *tag, *name, *where; short least, most; } SVC[DB_N] = {
  {"", "", "", 0, 0}, {"tb", "TorBox", "torbox.app \u203a Settings \u203a API key", 36, 36}, {"rd", "Real-Debrid", "real-debrid.com/apitoken", 40, 80},
  {"ad", "AllDebrid", "alldebrid.com/apikeys", 12, 64}, {"pm", "Premiumize", "premiumize.me/account", 10, 64}, {"dl", "Debrid-Link", "debrid-link.com/webapp/apikey", 16, 90}};
int lv_debrid_fits(int svc, const char *k) {
  const size_t n = strlen(k);
  if (svc <= DB_NONE || svc >= DB_N || n < (size_t)SVC[svc].least || n > (size_t)SVC[svc].most) return 0;
  if (svc == DB_TORBOX) return k[8] == '-' && k[13] == '-' && k[18] == '-' && k[23] == '-' && strspn(k, "0123456789abcdefABCDEF-") == n;
  for (size_t a = 0; a < n; a++) if (!isalnum((unsigned char)k[a]) && !(svc == DB_LINK && strchr("-_.", k[a]))) return 0;
  return 1;
}
static const char *bare(const char *k) { for (int d = 1; d < DB_N; d++) if (!strncmp(k, SVC[d].tag, 2) && k[2] == ':') return k + 3; return k; }
int lv_debrid_svc(const char *k) {
  for (int d = 1; d < DB_N; d++) if (!strncmp(k, SVC[d].tag, 2) && k[2] == ':') return lv_debrid_fits(d, k + 3) ? d : DB_NONE;
  return lv_debrid_fits(DB_TORBOX, k) ? DB_TORBOX : lv_debrid_fits(DB_REAL, k) ? DB_REAL : DB_NONE;
}
const char *lv_debrid_tag(int svc) { return svc > DB_NONE && svc < DB_N ? SVC[svc].tag : ""; }
const char *lv_debrid_name(int svc) { return svc > DB_NONE && svc < DB_N ? SVC[svc].name : ""; }
const char *lv_debrid_where(int svc) { return svc > DB_NONE && svc < DB_N ? SVC[svc].where : ""; }
int lv_debrid_tells(int svc) { return svc == DB_TORBOX || svc == DB_PREMIUM; }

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
static const char FORM[] = "application/x-www-form-urlencoded";
static int ask(LvHttp *h, const char *key, const char *url, const LvReq *more, const char *type, Json *j, uint8_t **b, volatile int *cancel, const char **err) {
  char auth[160], ty[120];
  const char *hd[3] = {auth, NULL, NULL};
  size_t n = 0;
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", bare(key));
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
// What went wrong, in words. Real-Debrid gives a number with it, the others a name (as each one's API documentation has them)
enum { WR_KEY, WR_PAID };
static const struct { const char *what, *name; signed char no[4]; } WRONG[] = {
  {"%s didn't take your key", " BAD_TOKEN NO_AUTH AUTH_MISSING_APIKEY AUTH_BAD_APIKEY authentication_failed badToken expired_token ", {8}},
  {"%s: this takes a paid plan", " PLAN_RESTRICTED_FEATURE MUST_BE_PREMIUM MAGNET_MUST_BE_PREMIUM notFreeHost ", {9, 20}},
  {"%s: your account is locked", " AUTH_USER_BANNED permission_denied unverifiedEmail ", {14, 15}}, {"%s is already fetching as much as your plan allows", " ACTIVE_LIMIT MAGNET_TOO_MANY_ACTIVE maxTransfer ", {21}},
  {"%s: your plan's limit is used up for now", " MONTHLY_LIMIT COOLDOWN_LIMIT FREE_TRIAL_LIMIT_REACHED account_limit_reached service_limit_reached maxData maxTorrent maxLink ", {18, 23, 36}},
  {"%s doesn't allow this network", " AUTH_BLOCKED NO_SERVER MAGNET_NO_SERVER ", {22}},
  {"%s won't fetch this torrent", " infringingTorrent infringingFile ", {28, 30, 35}}, {"%s: this torrent is too big", " DOWNLOAD_TOO_LARGE torrentTooBig ", {29}},
  {"%s was asked too often: wait a minute", " RATE_LIMIT_EXCEEDED rate_limit_reached floodDetected ", {5, 34}},
  {"%s isn't working right now", " AUTH_UNAVAILABLE service_down unknown_error internalError server_error ", {17, 19, 25}}};
#define WRONGS (int)(sizeof WRONG / sizeof *WRONG)
// (which of those an answer is, or -1; and what it says of it in its own words)
static int which(int svc, int st, const Json *j, char *says, size_t cap) {
  char n[44] = "", name[48] = "";
  says[0] = 0;
  const int no = j->t && svc == DB_REAL ? (int)json_gn(j, 0, "error_code") : 0;
  if (j->t && svc == DB_ALL) { // (the whole answer's, or that of the one torrent asked for)
    int e = json_get(j, 0, "error");
    const int m = json_get(j, json_get(j, 0, "data"), "magnets");
    if (e < 0 && m >= 0) e = json_get(j, j->t[m].type == J_ARR ? json_at(j, m, 0) : m, "error");
    json_gs(j, e, "code", n, sizeof n); json_gs(j, e, "message", says, cap);
  }
  else if (j->t && svc == DB_REAL) { json_gs(j, 0, "error", says, cap); for (char *c = says; *c; c++) if (*c == '_') *c = ' '; }
  else if (j->t) { json_gs(j, 0, svc == DB_PREMIUM ? "code" : "error", n, sizeof n); json_gs(j, 0, svc == DB_TORBOX ? "detail" : svc == DB_PREMIUM ? "message" : "error_description", says, cap); if (svc == DB_LINK && !says[0]) snprintf(says, cap, "%s", n); }
  if (n[0]) snprintf(name, sizeof name, " %s ", n);
  for (int k = 0; k < WRONGS; k++) {
    int it = name[0] && strstr(WRONG[k].name, name);
    for (int i = 0; i < 4; i++) it |= WRONG[k].no[i] && no == WRONG[k].no[i];
    if (it) return k;
  }
  return st == 401 || st == 403 ? WR_KEY : st == 429 ? 8 : -1;
}
static int refused(LvHttp *h, int svc, int st, const Json *j, const char **err) {
  char l[80] = "";
  if (st < 0) return -1; // (no answer: err says why)
  const int k = which(svc, st, j, l, sizeof l);
  if (k >= 0) return failed(h, err, WRONG[k].what, lv_debrid_name(svc), "");
  if (l[0]) return failed(h, err, "%s: %s", lv_debrid_name(svc), l);
  if (st >= 500) return failed(h, err, WRONG[9].what, lv_debrid_name(svc), "");
  snprintf(l, sizeof l, "answered %d", st);
  return failed(h, err, "%s %s", lv_debrid_name(svc), l);
}
// (only what's ready is wanted, and this isn't)
static int unready(LvHttp *h, int svc, const char **err) { return failed(h, err, "%s hasn't got this one ready%s", lv_debrid_name(svc), ""); }
// (put into the account for nothing: taken out again, as far as that goes)
static void take_out(LvHttp *h, const char *key, const char *url, const char *method, const char *body, volatile int *cancel) {
  Json j; uint8_t *b; const char *e = NULL;
  const LvReq rq = {.method = method, .body = body, .body_len = body ? strlen(body) : 0};
  ask(h, key, url, &rq, body ? FORM : NULL, &j, &b, cancel, &e);
  done(&j, &b);
}
static int nap(volatile int *cancel) { for (int k = 0; k < 10; k++) { if (cancel && *cancel) return 0; usleep(100000); } return 1; }
static int coming(LvHttp *h, int svc, int percent, const char **err) {
  char l[64];
  snprintf(l, sizeof l, "is fetching it (%d %%). Try again in a while", percent);
  return failed(h, err, "%s %s", lv_debrid_name(svc), l);
}
// What a service says of one it's fetching (part: percent, as finely as it has it; the others -1: it doesn't say)
typedef struct { int stage, seeds; double part, bytes, left; } Far;
#define FAR(s, p) (Far){.stage = (s), .part = (p), .seeds = -1, .bytes = -1, .left = -1}
static double says(const Json *j, int at, const char *name) { const int k = json_get(j, at, name); return k >= 0 && j->t[k].type == J_NUM ? json_gn(j, at, name) : -1; }
// (it isn't there yet, for the t-th time: a moment's rest, or 0: enough of that. few: the times it's asked when nobody waits for it)
typedef struct { int part, since, all, lost; double fine, from; int from_at; } Wait;
static int doze(Wait *t, int secs, volatile int *cancel) {
  for (int k = 0; k < secs; k++) if (!nap(cancel)) return 0;
  t->all += secs; t->since += secs;
  return 1;
}
static int rest(LvDebridWait *w, Wait *t, int nth, int few, Far f, volatile int *cancel) {
  const double fine = f.part > 0 ? f.part < 100 ? f.part : 100 : 0; // (not a number is none)
  const int part = (int)fine;
  if (fine > t->fine + 0.005) t->since = 0; // (a big one goes on for minutes before a whole percent is there)
  if (fine > t->fine || !nth) { t->part = part; t->fine = fine; }
  t->lost = 0;
  if (!w || w->only) { if (nth >= few) return 0; }
  else {
    // (how long still: as it says, or as fast as it has gone since it was looked at)
    if (!nth || fine < t->from) { t->from = fine; t->from_at = t->all; }
    const int went = t->all - t->from_at;
    if (!(f.left >= 0) && went >= 6 && fine > t->from + 0.3) f.left = (100 - fine) * went / (fine - t->from);
    w->percent = part; w->kbs = f.bytes >= 0 && f.bytes < 1e12 ? (int)(f.bytes / 1000) : -1; w->seeds = f.seeds;
    w->left = f.stage == DW_FETCH && f.left >= 0 && f.left < 86400 && fine > 0 ? (int)f.left : -1;
    w->still = t->since; w->lost = 0; w->stage = f.stage;
    if (t->all >= w->most || (!w->patient && t->since >= STILL)) return 0;
  }
  return doze(t, nth < 8 || fine >= 80 || f.stage == DW_MOVE ? 1 : 3, cancel); // (as good as there: asked each second, it plays at once then)
}
// It couldn't be asked just now (the Wi-Fi went, the Vita slept, the service had too much to do): asked again. 0: that's an answer, or enough
static int again(LvDebridWait *w, Wait *t, int st, volatile int *cancel) {
  if (!w || w->only || !w->patient || (st >= 0 && st < 500 && st != 429) || (cancel && *cancel) || t->all >= w->most || (st > 0 && ++t->lost > 12)) return 0;
  w->lost = 1;
  return doze(t, 3, cancel);
}
static void opens(LvDebridWait *w) { if (w) { w->percent = 100; w->still = w->lost = 0; w->left = -1; w->stage = DW_OPEN; } } // (it's there: its address is asked for)
// (of the files in the list at `list`, that with the episode: where it is in j. -1: none; -2: not to be shown. in: what a folder's own list is called)
typedef struct { char (*nm)[300]; const char *np[FILES]; double sz[FILES]; int at[FILES], n; } Listed;
static void listed(Listed *f, const Json *j, int list, const char *nkey, const char *skey, const char *in, int deep) {
  if (list < 0 || j->t[list].type != J_ARR) return;
  for (int k = json_at(j, list, 0); k >= 0 && f->n < FILES; k = json_next(j, list, k)) {
    const int d = in && deep < 6 ? json_get(j, k, in) : -1;
    if (d >= 0) { listed(f, j, d, nkey, skey, in, deep + 1); continue; }
    json_gs(j, k, nkey, f->nm[f->n], sizeof *f->nm);
    f->np[f->n] = f->nm[f->n]; f->sz[f->n] = json_gn(j, k, skey); f->at[f->n] = k;
    f->n++;
  }
}
static int choose(const Json *j, int list, const char *nkey, const char *skey, const char *in, int ep) {
  Listed *f = calloc(1, sizeof *f);
  int r = -1;
  if (f && (f->nm = calloc(FILES, sizeof *f->nm))) {
    listed(f, j, list, nkey, skey, in, 0);
    const int at = lv_debrid_pick(f->np, f->sz, f->n, ep);
    if (at >= 0) r = lv_torrent_never(f->nm[at]) ? -2 : f->at[at];
  }
  if (f) free(f->nm);
  free(f);
  return r;
}
static int not_in(LvHttp *h, int r, const char **err) { // (what choose said, said)
  failed(h, err, "%s%s", r == -2 ? "Not shown (its tags)" : "That episode isn't in the torrent", "");
  return r == -2 ? -2 : -1;
}
static void magnet(const char *hash, char *out, size_t cap) {
  snprintf(out, cap, "magnet:?xt=urn:btih:%s&tr=http%%3A%%2F%%2Fsukebei.tracker.wf%%3A8888%%2Fannounce&tr=udp%%3A%%2F%%2Fopen.stealth.si%%3A80%%2Fannounce", hash);
}
static int from_torbox(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  static const char LINE[] = "lvform7d1b0c";
  char u[400], m[300], body[800];
  Json j; uint8_t *b;
  const int only = w && w->only;
  magnet(hash, m, sizeof m);
  const int bn = snprintf(body, sizeof body, "--%s\r\nContent-Disposition: form-data; name=\"magnet\"\r\n\r\n%s\r\n--%s\r\nContent-Disposition: form-data; name=\"allow_zip\"\r\n\r\nfalse\r\n%s--%s--\r\n", LINE, m, LINE,
                          only ? "--lvform7d1b0c\r\nContent-Disposition: form-data; name=\"add_only_if_cached\"\r\n\r\ntrue\r\n" : "", LINE);
  const LvReq rq = {.body = body, .body_len = (size_t)bn};
  snprintf(u, sizeof u, "multipart/form-data; boundary=%s", LINE);
  int st = ask(h, key, LV_TORBOX "/createtorrent", &rq, u, &j, &b, cancel, err);
  const long id = j.t ? (long)json_gn(&j, json_get(&j, 0, "data"), "torrent_id") : 0;
  if (id <= 0) { char l[80]; const int r = only && st > 0 && st < 500 && j.t && which(DB_TORBOX, st, &j, l, sizeof l) < 0 ? unready(h, DB_TORBOX, err) : refused(h, DB_TORBOX, st, &j, err); done(&j, &b); return r; }
  done(&j, &b);
  long file = -1;
  Wait wait = {0};
  for (int t = 0, r = -1; file < 0; t++) {
    snprintf(u, sizeof u, LV_TORBOX "/mylist?id=%ld&bypass_cache=true", id);
    st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err);
    const int d = j.t ? json_get(&j, 0, "data") : -1;
    if (st != 200 || d < 0) { r = refused(h, DB_TORBOX, st, &j, err); done(&j, &b); if (again(w, &wait, st, cancel)) continue; return r; }
    // (finished: by itself; present: where it can be had from. A moment lies between the two)
    const int fin = json_get(&j, d, "download_finished"), at = json_get(&j, d, "download_present"), files = json_get(&j, d, "files");
    const int whole = fin >= 0 && j.t[fin].type == J_TRUE, there = whole && (at < 0 || j.t[at].type != J_FALSE);
    char state[40];
    json_gs(&j, d, "download_state", state, sizeof state);
    Far far = FAR(whole ? DW_MOVE : !strncmp(state, "meta", 4) ? DW_FIND : strstr(state, "queued") ? DW_QUEUE : DW_FETCH, json_gn(&j, d, "progress") * 100);
    far.seeds = (int)says(&j, d, "seeds"); far.bytes = says(&j, d, "download_speed"); far.left = says(&j, d, "eta");
    if (!(far.left > 0)) far.left = -1;
    if (there && files >= 0 && j.t[files].type == J_ARR && j.t[files].size) {
      r = choose(&j, files, "name", "size", NULL, ep);
      if (r >= 0) file = (long)json_gn(&j, r, "id");
      done(&j, &b);
      if (r < 0) return not_in(h, r, err);
      break;
    }
    done(&j, &b);
    if (!rest(w, &wait, t, 5, far, cancel)) return only ? unready(h, DB_TORBOX, err) : coming(h, DB_TORBOX, wait.part, err);
  }
  opens(w);
  snprintf(u, sizeof u, LV_TORBOX "/requestdl?token=%s&torrent_id=%ld&file_id=%ld", bare(key), id, file);
  while ((st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err)) != 200 && again(w, &wait, st, cancel)) done(&j, &b);
  if (st == 200 && j.t) json_gs(&j, 0, "data", url, cap);
  const int ok = st == 200 && !strncmp(url, "http", 4), r = ok ? 0 : refused(h, DB_TORBOX, st, &j, err);
  if (!ok) url[0] = 0;
  done(&j, &b);
  return r;
}

// (Real-Debrid keeps a new entry each time it's given a torrent: the same one again while the app runs. Premiumize's and Debrid-Link's,
//  which are of the whole torrent: ep -1 and -2)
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
    if (st != 200 || !j.t) { const int r = refused(h, DB_REAL, st, &j, err); done(&j, &b); if (again(w, &wait, st, cancel)) continue; return r; }
    json_gs(&j, 0, "status", state, sizeof state);
    Far far = FAR(!strcmp(state, "magnet_conversion") ? DW_FIND : !strcmp(state, "queued") ? DW_QUEUE : !strcmp(state, "compressing") || !strcmp(state, "uploading") ? DW_MOVE : DW_FETCH, json_gn(&j, 0, "progress"));
    far.seeds = (int)says(&j, 0, "seeders"); far.bytes = says(&j, 0, "speed");
    if (!strcmp(state, "waiting_files_selection") && !chosen) {
      const int r = choose(&j, json_get(&j, 0, "files"), "path", "bytes", NULL, ep);
      const long file = r >= 0 ? (long)json_gn(&j, r, "id") : -1;
      done(&j, &b);
      if (r < 0) return not_in(h, r, err);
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
    if (!rest(w, &wait, t, 7, far, cancel)) {
      if (!w || !w->only) return coming(h, DB_REAL, wait.part, err);
      snprintf(u, sizeof u, LV_REALDEBRID "/torrents/delete/%s", id);
      if (!cancel || !*cancel) take_out(h, key, u, "DELETE", NULL, cancel);
      had_keep(hash, ep, "");
      return unready(h, DB_REAL, err);
    }
  }
  opens(w);
  form("link", link, body, sizeof body);
  const LvReq rq = {.body = body, .body_len = strlen(body)};
  while ((st = ask(h, key, LV_REALDEBRID "/unrestrict/link", &rq, FORM, &j, &b, cancel, err)) != 200 && again(w, &wait, st, cancel)) done(&j, &b);
  if (st == 200 && j.t) json_gs(&j, 0, "download", url, cap);
  const int ok = st == 200 && !strncmp(url, "http", 4), r = ok ? 0 : refused(h, DB_REAL, st, &j, err);
  if (!ok) url[0] = 0;
  done(&j, &b);
  return r;
}
static int got(LvHttp *h, int svc, int st, Json *j, uint8_t **b, const char *u, char *url, size_t cap, const char **err) { // (the file's address, or what's wrong)
  const int ok = !strncmp(u, "https://", 8) || !strncmp(u, "http://", 7), r = ok ? 0 : refused(h, svc, st, j, err);
  if (ok) snprintf(url, cap, "%s", u);
  done(j, b);
  return r;
}
static int first_of(const Json *j, int at) { return at >= 0 && j->t[at].type == J_ARR ? json_at(j, at, 0) : at; } // (a list's first; or the one thing that came in its place)
static int from_all(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  char u[1400], m[400], body[1600];
  Json j; uint8_t *b;
  LvReq rq = {.body = body};
  magnet(hash, m, sizeof m); form("magnets%5B%5D", m, body, sizeof body);
  rq.body_len = strlen(body);
  int st = ask(h, key, LV_ALLDEBRID "/v4/magnet/upload", &rq, FORM, &j, &b, cancel, err);
  int at = j.t ? first_of(&j, json_get(&j, json_get(&j, 0, "data"), "magnets")) : -1;
  const double id = at >= 0 ? json_gn(&j, at, "id") : 0;
  if (id <= 0) { const int r = refused(h, DB_ALL, st, &j, err); done(&j, &b); return r; }
  int ready = json_get(&j, at, "ready");
  ready = ready >= 0 && j.t[ready].type == J_TRUE;
  done(&j, &b);
  Wait wait = {0};
  snprintf(m, sizeof m, "id=%.0f", id);
  rq = (LvReq){.body = m, .body_len = strlen(m)};
  for (int t = 0; !ready; t++) {
    st = ask(h, key, LV_ALLDEBRID "/v4.1/magnet/status", &rq, FORM, &j, &b, cancel, err);
    at = j.t ? first_of(&j, json_get(&j, json_get(&j, 0, "data"), "magnets")) : -1;
    if (st != 200 || at < 0 || json_get(&j, at, "statusCode") < 0) { const int r = refused(h, DB_ALL, st, &j, err); done(&j, &b); if (again(w, &wait, st, cancel)) continue; return r; }
    const int code = (int)json_gn(&j, at, "statusCode"); // (0 before its turn; 1 on its way; 2, 3 put in its place; 4 there)
    const double all = json_gn(&j, at, "size");
    Far far = FAR(code == 0 ? DW_QUEUE : code == 1 ? DW_FETCH : DW_MOVE, all > 0 ? json_gn(&j, at, "downloaded") * 100 / all : 0);
    far.seeds = (int)says(&j, at, "seeders"); far.bytes = says(&j, at, "downloadSpeed");
    done(&j, &b);
    if (code == 4) break;
    if (code > 4) return failed(h, err, "%s can't get this torrent%s", lv_debrid_name(DB_ALL), "");
    if (!rest(w, &wait, t, 5, far, cancel)) {
      if (!w || !w->only) return coming(h, DB_ALL, wait.part, err);
      if (!cancel || !*cancel) take_out(h, key, LV_ALLDEBRID "/v4/magnet/delete", NULL, m, cancel);
      return unready(h, DB_ALL, err);
    }
  }
  opens(w);
  snprintf(body, sizeof body, "id%%5B%%5D=%.0f", id);
  rq = (LvReq){.body = body, .body_len = strlen(body)};
  while ((st = ask(h, key, LV_ALLDEBRID "/v4/magnet/files", &rq, FORM, &j, &b, cancel, err)) != 200 && again(w, &wait, st, cancel)) done(&j, &b);
  at = j.t ? first_of(&j, json_get(&j, json_get(&j, 0, "data"), "magnets")) : -1;
  const int files = at >= 0 ? json_get(&j, at, "files") : -1;
  if (st != 200 || files < 0) { const int r = refused(h, DB_ALL, st, &j, err); done(&j, &b); return r; }
  const int f = choose(&j, files, "n", "s", "e", ep);
  if (f >= 0) json_gs(&j, f, "l", u, sizeof u);
  done(&j, &b);
  if (f < 0) return not_in(h, f, err);
  form("link", u, body, sizeof body);
  rq.body_len = strlen(body);
  while ((st = ask(h, key, LV_ALLDEBRID "/v4/link/unlock", &rq, FORM, &j, &b, cancel, err)) != 200 && again(w, &wait, st, cancel)) done(&j, &b);
  if (j.t) json_gs(&j, json_get(&j, 0, "data"), "link", u, sizeof u); else u[0] = 0;
  return got(h, DB_ALL, st, &j, &b, u, url, cap, err);
}
static int from_premium(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  char u[1400], m[400], body[1600], id[40], state[24], l[80];
  Json j; uint8_t *b;
  LvReq rq = {.body = body};
  Wait wait = {0};
  magnet(hash, m, sizeof m); form("src", m, body, sizeof body);
  rq.body_len = strlen(body);
  had_find(hash, -1, id, sizeof id);
  for (int t = 0, over = 0; ; t++) {
    // (what it has comes at once, every file with its address)
    int st = ask(h, key, LV_PREMIUMIZE "/transfer/directdl", &rq, FORM, &j, &b, cancel, err);
    const int files = st == 200 && j.t ? json_get(&j, 0, "content") : -1;
    if (files >= 0 && j.t[files].type == J_ARR && j.t[files].size) {
      const int f = choose(&j, files, "path", "size", NULL, ep);
      if (f < 0) { done(&j, &b); return not_in(h, f, err); }
      json_gs(&j, f, "link", u, sizeof u);
      return got(h, DB_PREMIUM, st, &j, &b, u, url, cap, err);
    }
    if (st != 200 || !j.t || which(DB_PREMIUM, st, &j, l, sizeof l) >= 0 || over) {
      const int r = refused(h, DB_PREMIUM, st, &j, err);
      done(&j, &b);
      if (again(w, &wait, st, cancel)) continue;
      // (finished a moment ago, and not to be had yet)
      if (over && st == 200 && w && w->patient && ++wait.lost <= 8 && doze(&wait, 2, cancel)) continue;
      return r;
    }
    done(&j, &b);
    if (w && w->only) return unready(h, DB_PREMIUM, err);
    for (; !over; t++) {
      if (!id[0]) {
        st = ask(h, key, LV_PREMIUMIZE "/transfer/create", &rq, FORM, &j, &b, cancel, err);
        if (j.t) json_gs(&j, 0, "id", id, sizeof id);
        if (!id[0]) { const int r = refused(h, DB_PREMIUM, st, &j, err); done(&j, &b); return r; }
        done(&j, &b);
        had_keep(hash, -1, id);
      }
      st = ask(h, key, LV_PREMIUMIZE "/transfer/list", NULL, NULL, &j, &b, cancel, err);
      const int all = st == 200 && j.t ? json_get(&j, 0, "transfers") : -1;
      if (all < 0) { const int r = refused(h, DB_PREMIUM, st, &j, err); done(&j, &b); if (again(w, &wait, st, cancel)) continue; return r; }
      int at = -1;
      for (int k = json_at(&j, all, 0); k >= 0 && at < 0; k = json_next(&j, all, k)) if (!strcmp(json_gs(&j, k, "id", l, sizeof l), id)) at = k;
      if (at < 0 && !t) { done(&j, &b); id[0] = 0; continue; } // (cleared from the account since)
      snprintf(state, sizeof state, "%s", at >= 0 ? json_gs(&j, at, "status", l, sizeof l) : "finished");
      // (it says how fast and how long in a sentence only: worked out here, rest)
      const Far far = FAR(!strcmp(state, "queued") ? DW_QUEUE : !strcmp(state, "waiting") ? DW_FIND : DW_FETCH, at >= 0 ? json_gn(&j, at, "progress") * 100 : 100);
      done(&j, &b);
      over = !strcmp(state, "finished") || !strcmp(state, "seeding");
      if (over) break;
      if (!strcmp(state, "error")) { had_keep(hash, -1, ""); return failed(h, err, "%s can't get this torrent%s", lv_debrid_name(DB_PREMIUM), ""); }
      if (!rest(w, &wait, t, 5, far, cancel)) return coming(h, DB_PREMIUM, wait.part, err);
    }
  }
}
static int from_link(LvHttp *h, const char *key, const char *hash, int ep, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  char u[1400], m[400], body[600], id[40], l[80];
  Json j; uint8_t *b;
  Wait wait = {0};
  const int only = w && w->only;
  int st;
  had_find(hash, -2, id, sizeof id);
  for (int t = 0; ; t++) {
    if (!id[0]) {
      magnet(hash, m, sizeof m);
      snprintf(body, sizeof body, "{\"url\":\"%s\",\"async\":true}", only ? hash : m); // (by its hash alone: taken only if it's there already)
      const LvReq rq = {.body = body, .body_len = strlen(body)};
      st = ask(h, key, LV_DEBRIDLINK "/seedbox/add", &rq, "application/json", &j, &b, cancel, err);
      if (j.t) json_gs(&j, json_get(&j, 0, "value"), "id", id, sizeof id);
      if (!id[0]) { // (it may be in the account already)
        const int known = st < 0 || !j.t || which(DB_LINK, st, &j, l, sizeof l) >= 0, r = refused(h, DB_LINK, st, &j, err);
        done(&j, &b);
        if (known) return r;
        const char *e = NULL;
        ask(h, key, LV_DEBRIDLINK "/seedbox/list?perPage=100", NULL, NULL, &j, &b, cancel, &e);
        const int all = j.t ? json_get(&j, 0, "value") : -1;
        for (int k = all >= 0 ? json_at(&j, all, 0) : -1; k >= 0 && !id[0]; k = json_next(&j, all, k)) if (!strcasecmp(json_gs(&j, k, "hashString", l, sizeof l), hash)) json_gs(&j, k, "id", id, sizeof id);
        if (!id[0]) { done(&j, &b); return only ? unready(h, DB_LINK, err) : r; }
      }
      done(&j, &b);
      if (strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(id)) return failed(h, err, "%s %s", lv_debrid_name(DB_LINK), "answered something else");
      had_keep(hash, -2, id);
    }
    snprintf(u, sizeof u, LV_DEBRIDLINK "/seedbox/list?ids=%s", id);
    st = ask(h, key, u, NULL, NULL, &j, &b, cancel, err);
    const int at = st == 200 && j.t ? first_of(&j, json_get(&j, 0, "value")) : -1;
    if (st == 200 && at < 0 && !t) { done(&j, &b); id[0] = 0; continue; } // (deleted from the account since)
    if (at < 0) { const int r = refused(h, DB_LINK, st, &j, err); done(&j, &b); if (again(w, &wait, st, cancel)) continue; return r; }
    const int files = json_get(&j, at, "files");
    const double part = json_gn(&j, at, "downloadPercent");
    Far far = FAR(part >= 100 ? DW_MOVE : DW_FETCH, part);
    far.seeds = (int)says(&j, at, "peersConnected"); far.bytes = says(&j, at, "downloadSpeed");
    if (files >= 0 && j.t[files].type == J_ARR && j.t[files].size) {
      const int f = choose(&j, files, "name", "size", NULL, ep);
      if (f < 0) { done(&j, &b); return not_in(h, f, err); }
      if ((part >= 100 || json_gn(&j, f, "downloadPercent") >= 100) && json_gs(&j, f, "downloadUrl", u, sizeof u)[0]) return got(h, DB_LINK, st, &j, &b, u, url, cap, err);
    }
    done(&j, &b);
    if (!rest(w, &wait, t, 5, far, cancel)) {
      if (!only) return coming(h, DB_LINK, wait.part, err);
      snprintf(u, sizeof u, LV_DEBRIDLINK "/seedbox/%s/remove", id);
      if (!cancel || !*cancel) take_out(h, key, u, "DELETE", NULL, cancel);
      had_keep(hash, -2, "");
      return unready(h, DB_LINK, err);
    }
  }
}
int lv_debrid_link(LvHttp *h, const char *key, const char *page, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err) {
  static int (*const FROM[DB_N])(LvHttp *, const char *, const char *, int, char *, size_t, LvDebridWait *, volatile int *, const char **) = {NULL, from_torbox, from_real, from_all, from_premium, from_link};
  const char *f = strchr(page, '#');
  char hash[41];
  url[0] = 0;
  if (!f || strspn(f + 1, "0123456789abcdef") != 40 || f[41] != '/') { *err = "Not a torrent"; return -1; }
  memcpy(hash, f + 1, 40); hash[40] = 0;
  const int svc = lv_debrid_svc(key);
  if (svc == DB_NONE) { *err = key[0] ? "That Debrid key isn't one: enter it again" : "Needs your Debrid account's API key"; return -1; }
  if (w) { w->percent = w->still = w->lost = 0; w->kbs = w->seeds = w->left = -1; w->stage = DW_ASK; }
  const int r = FROM[svc](h, key, hash, atoi(f + 42), url, cap, w, cancel, err);
  if (!r) opens(w); else if (w) w->stage = 0; // (there: the screen says so till it plays)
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
  static const char *const ME[DB_N] = {"", LV_TORBOX_ME, LV_REALDEBRID "/user", LV_ALLDEBRID "/v4/user", LV_PREMIUMIZE "/account/info", LV_DEBRIDLINK "/account/infos"};
  const int svc = lv_debrid_svc(key);
  Json j; uint8_t *b;
  char t[40], l[80];
  memset(a, 0, sizeof *a);
  if (svc == DB_NONE) { *err = "That Debrid key isn't one"; return -1; }
  const int st = ask(h, key, ME[svc], NULL, NULL, &j, &b, cancel, err), good = st == 200 && j.t;
  const int w = st > 0 && j.t ? which(svc, st, &j, l, sizeof l) : st == 401 || st == 403 ? WR_KEY : -1;
  int r = 0, d;
  if (good && svc == DB_TORBOX && json_get(&j, d = json_get(&j, 0, "data"), "plan") >= 0) {
    const int plan = (int)json_gn(&j, d, "plan");
    a->state = plan > 0 ? DA_GOOD : DA_UNPAID;
    if (plan >= 0 && plan < 4) snprintf(a->plan, sizeof a->plan, "%s", PLAN[plan]);
    a->until = plan > 0 ? when(json_gs(&j, d, "premium_expires_at", t, sizeof t)) : 0;
  } else if (good && svc == DB_REAL && json_gs(&j, 0, "type", t, sizeof t)[0]) {
    a->state = !strcmp(t, "premium") ? DA_GOOD : DA_UNPAID;
    a->until = a->state == DA_GOOD ? when(json_gs(&j, 0, "expiration", t, sizeof t)) : 0;
  } else if (good && svc == DB_ALL && json_get(&j, d = json_get(&j, json_get(&j, 0, "data"), "user"), "isPremium") >= 0) {
    const int trial = json_get(&j, d, "isTrial"), on = j.t[json_get(&j, d, "isPremium")].type == J_TRUE;
    a->state = on || (trial >= 0 && j.t[trial].type == J_TRUE) ? DA_GOOD : DA_UNPAID;
    if (a->state == DA_GOOD && !on) snprintf(a->plan, sizeof a->plan, "Trial");
    a->until = on ? strtoll(json_gs(&j, d, "premiumUntil", t, sizeof t), NULL, 10) : 0;
  } else if (good && svc == DB_PREMIUM && json_get(&j, 0, "premium_until") >= 0) {
    a->until = strtoll(json_gs(&j, 0, "premium_until", t, sizeof t), NULL, 10);
    a->state = a->until > 0 ? DA_GOOD : DA_UNPAID;
  } else if (good && svc == DB_LINK && json_get(&j, d = json_get(&j, 0, "value"), "accountType") >= 0) {
    const int type = (int)json_gn(&j, d, "accountType");
    const double left = json_gn(&j, d, "premiumLeft");
    a->state = type > 0 ? DA_GOOD : DA_UNPAID;
    if (type == 2) snprintf(a->plan, sizeof a->plan, "Lifetime"); else if (type > 0 && left > 0) a->until = (long long)time(NULL) + (long long)left;
  } else if (st == 403 && j.t && svc == DB_TORBOX && !strcmp(json_gs(&j, 0, "error", t, sizeof t), "AUTH_ERROR")) r = refused(h, svc, 503, &(Json){0}, err); // (it couldn't look at it: not the key's fault)
  else if (w == WR_PAID) a->state = DA_UNPAID;
  else if (w == WR_KEY || st == 401 || st == 403) a->state = DA_REFUSED;
  else r = refused(h, svc, st, &j, err);
  if (!r && a->state != DA_REFUSED && !a->plan[0] && svc != DB_TORBOX) snprintf(a->plan, sizeof a->plan, "%s", a->state == DA_GOOD ? "Premium" : "Free");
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
  const int svc = lv_debrid_svc(key), tb = svc == DB_TORBOX;
  memset(has, 0, (size_t)n);
  if (!lv_debrid_tells(svc) || n <= 0) return -1;
  if (n > 90) n = 90;
  const size_t room = (size_t)n * 56 + 32;
  char *body = malloc(room);
  if (!body) return -1;
  size_t o = tb ? (size_t)snprintf(body, room, "{\"hashes\":[") : 0;
  for (int k = 0; k < n; k++) o += (size_t)snprintf(body + o, room - o, tb ? "%s\"%s\"" : "%sitems%%5B%%5D=%s", !k ? "" : tb ? "," : "&", hash[k]);
  if (tb) o += (size_t)snprintf(body + o, room - o, "]}");
  const LvReq rq = {.body = body, .body_len = o};
  Json j; uint8_t *b; const char *err = NULL;
  const int st = ask(h, key, tb ? LV_TORBOX "/checkcached?format=object" : LV_PREMIUMIZE "/cache/check", &rq, tb ? "application/json" : FORM, &j, &b, cancel, &err);
  int d = st == 200 && j.t ? json_get(&j, 0, tb ? "data" : "response") : -1;
  if (d >= 0 && !tb && j.t[d].type != J_ARR) d = -1;
  if (d >= 0 && tb) for (int k = 0; j.t[d].type == J_OBJ && k < n; k++) has[k] = json_get(&j, d, hash[k]) >= 0;
  else if (d >= 0) for (int k = 0, at = json_at(&j, d, 0); at >= 0 && k < n; k++, at = json_next(&j, d, at)) has[k] = j.t[at].type == J_TRUE;
  done(&j, &b);
  free(body);
  return d >= 0 ? 0 : -1;
}
