// Google Drive's files for the sync (drive_in.h): the list of them, ids given out beforehand, folders, and files up and
// down, each checked against Drive's own md5 and gone on with where it broke off.
#include "drive_in.h"
#include "lvcrypt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const char *const JSON_BODY[] = {"Content-Type: application/json; charset=UTF-8", NULL};

// ---------- what Drive tells of its files ----------
static void file_in(const Json *j, int o, DrvFile *f) {
  char size[24];
  json_gs(j, o, "id", f->id, sizeof f->id);
  json_gs(j, o, "name", f->name, sizeof f->name);
  json_str(j, json_at(j, json_get(j, o, "parents"), 0), f->parent, sizeof f->parent);
  json_gs(j, o, "mimeType", f->mime, sizeof f->mime);
  json_gs(j, o, "md5Checksum", f->md5, sizeof f->md5);
  json_gs(j, o, "size", size, sizeof size);
  f->size = atoll(size);
  const int t = json_get(j, o, "trashed");
  f->trashed = t >= 0 && j->t[t].type == J_TRUE;
}
int drv_list(const char *q, int (*each)(void *u, const DrvFile *f), void *u, const char **why) {
  char *url = malloc(7400), *qe = malloc(3000), *te = malloc(3700), *next = malloc(1200);
  DrvFile *f = malloc(sizeof *f);
  int r = -1, enough = 0;
  if (!url || !qe || !te || !next || !f) { *why = NO_MEM; goto out; }
  drv_url_enc(q ? q : "trashed = false", qe, 3000);
  next[0] = 0;
  do {
    te[0] = 0;
    if (next[0]) drv_url_enc(next, te, 3700);
    snprintf(url, 7400, "%s?q=%s&pageSize=1000&spaces=drive&fields=nextPageToken,files(id,name,mimeType,parents,md5Checksum,size)%s%s", drv_files, qe, te[0] ? "&pageToken=" : "", te);
    Json j;
    uint8_t *raw = NULL;
    if (drv_call_json(url, NULL, &j, &raw, why) != 0) goto out;
    const int files = json_get(&j, 0, "files");
    int broken = files < 0;
    for (int o = json_at(&j, files, 0); o >= 0 && !enough; o = json_next(&j, files, o)) { file_in(&j, o, f); if (f->id[0]) enough = each(u, f); }
    json_gs(&j, 0, "nextPageToken", next, 1200);
    broken |= strlen(next) >= 1199; // (cut short: the rest couldn't be asked for)
    json_free(&j);
    free(raw);
    if (broken) { *why = "Drive's list of files came back broken. Nothing was changed."; goto out; }
  } while (next[0] && !enough && !drv_cancel);
  r = drv_cancel ? -1 : 0;
out:
  free(url); free(qe); free(te); free(next); free(f);
  return r;
}
int drv_about(const char *id, DrvFile *f, const char **why) {
  char url[360];
  Json j;
  uint8_t *raw = NULL;
  snprintf(url, sizeof url, "%s/%s?fields=id,name,mimeType,parents,md5Checksum,size,trashed", drv_files, id);
  const int r = drv_call_json(url, NULL, &j, &raw, why);
  if (r == -404) return 1;
  if (r != 0) return -1;
  file_in(&j, 0, f);
  json_free(&j);
  free(raw);
  return f->trashed || !f->id[0];
}

// ---------- ids ----------
static char (*fresh_id)[64];
static int nfresh, fresh_at, fresh_none, fresh_want;
void drv_ids_want(int n) { fresh_want = n; }
int drv_new_id(char *out, size_t cap) {
  out[0] = 0;
  if (fresh_at >= nfresh && !fresh_none) {
    char url[300];
    Json j;
    uint8_t *raw = NULL;
    const char *why = NULL;
    snprintf(url, sizeof url, "%s/generateIds?count=%d&space=drive&fields=ids", drv_files, fresh_want < 10 ? 10 : fresh_want > 1000 ? 1000 : fresh_want);
    nfresh = fresh_at = 0;
    if (drv_call_json(url, NULL, &j, &raw, &why) == 0) {
      const int a = json_get(&j, 0, "ids"), n = a >= 0 ? j.t[a].size : 0;
      free(fresh_id);
      fresh_id = n > 0 ? calloc((size_t)n, sizeof *fresh_id) : NULL;
      for (int o = json_at(&j, a, 0), k = 0; fresh_id && o >= 0 && k < n; o = json_next(&j, a, o), k++) { json_str(&j, o, fresh_id[nfresh], sizeof *fresh_id); nfresh += fresh_id[nfresh][0] != 0; }
      json_free(&j);
      free(raw);
    }
    fresh_none = !nfresh;
  }
  if (fresh_at >= nfresh) return -1;
  snprintf(out, cap, "%s", fresh_id[fresh_at++]);
  fresh_want--;
  return 0;
}
void drv_ids_over(void) { free(fresh_id); fresh_id = NULL; nfresh = fresh_at = fresh_none = fresh_want = 0; }

// ---------- folders, names ----------
int drv_make_folder(const char *name, const char *parent, char *id_out, size_t cap, const char **why) {
  char ne[600], id[80], as[96] = "", meta[900], url[240];
  drv_json_esc(name, ne, sizeof ne);
  if (drv_new_id(id, sizeof id) == 0) snprintf(as, sizeof as, "\"id\":\"%s\",", id);
  snprintf(meta, sizeof meta, "{%s\"name\":\"%s\",\"mimeType\":\"" FOLDER_MIME "\",\"parents\":[\"%s\"]}", as, ne, parent);
  snprintf(url, sizeof url, "%s?fields=id", drv_files);
  const LvReq rq = {.method = "POST", .headers = JSON_BODY, .body = meta, .body_len = strlen(meta)};
  Json j;
  uint8_t *raw = NULL;
  const int r = drv_call_json(url, &rq, &j, &raw, why);
  if (r == -409 && id[0]) { snprintf(id_out, cap, "%s", id); return 0; } // (made already: only its answer was lost)
  if (r != 0) return -1;
  json_gs(&j, 0, "id", id_out, cap);
  json_free(&j);
  free(raw);
  if (!id_out[0]) *why = "Drive made no folder";
  return id_out[0] ? 0 : -1;
}
static int child(const char *parent, const char *name, const char *mime, char *id, size_t cap, const char **why) { // (of several, the oldest)
  char nq[300], q[700], qe[1800], url[2100];
  size_t n = 0;
  for (const char *c = name; *c && n + 3 < sizeof nq; c++) { if (*c == '\'' || *c == '\\') nq[n++] = '\\'; nq[n++] = *c; }
  nq[n] = 0;
  snprintf(q, sizeof q, "name = '%s' and %s%s%s'%s' in parents and trashed = false", nq, mime ? "mimeType = '" : "", mime ? mime : "", mime ? "' and " : "", parent);
  drv_url_enc(q, qe, sizeof qe);
  snprintf(url, sizeof url, "%s?q=%s&fields=files(id)&orderBy=createdTime", drv_files, qe);
  Json j;
  uint8_t *raw = NULL;
  id[0] = 0;
  if (drv_call_json(url, NULL, &j, &raw, why) != 0) return -1;
  const int first = json_at(&j, json_get(&j, 0, "files"), 0);
  if (first >= 0) json_gs(&j, first, "id", id, cap);
  json_free(&j);
  free(raw);
  return 0;
}
int drv_child(const char *parent, const char *name, char *id, size_t cap, const char **why) { return child(parent, name, NULL, id, cap, why); }
int drv_root(const char *folder, char id[80], int make, const char **why) {
  DrvFile *f = malloc(sizeof *f);
  if (!f) { *why = NO_MEM; return -1; }
  const int is = id[0] ? drv_about(id, f, why) : 1, named = is == 0 && !strcmp(f->name, folder);
  char known[80];
  free(f);
  if (is < 0 || named) return is;
  snprintf(known, sizeof known, "%s", is ? "" : id);
  if (child("root", folder, FOLDER_MIME, id, 80, why) != 0) return -1;
  if (!id[0]) snprintf(id, 80, "%s", known); // (it's been given another name there, and there's no other)
  if (id[0]) return 0;
  return !make ? 1 : drv_make_folder(folder, "root", id, 80, why);
}
int drv_move(const char *id, const char *name, const char *from, const char *to, const char **why) {
  char ne[1700], meta[1800], url[560];
  drv_json_esc(name, ne, sizeof ne);
  snprintf(meta, sizeof meta, "{\"name\":\"%s\"}", ne);
  if (!strcmp(from, to)) snprintf(url, sizeof url, "%s/%s?fields=id", drv_files, id);
  else snprintf(url, sizeof url, "%s/%s?addParents=%s&removeParents=%s&fields=id", drv_files, id, to, from);
  const LvReq rq = {.method = "PATCH", .headers = JSON_BODY, .body = meta, .body_len = strlen(meta)};
  uint8_t *o = NULL;
  size_t n;
  const int st = drv_call(url, &rq, &o, &n, why);
  free(o);
  if (st != 200 && (!*why || !**why)) *why = "Drive didn't rename the file";
  return st == 200 ? 0 : -1;
}
int drv_trash(const char *id, const char **why) {
  char url[300];
  snprintf(url, sizeof url, "%s/%s", drv_files, id);
  const LvReq rq = {.method = "PATCH", .headers = JSON_BODY, .body = "{\"trashed\":true}", .body_len = 16};
  uint8_t *o = NULL;
  size_t n;
  const int st = drv_call(url, &rq, &o, &n, why);
  free(o);
  if (st != 200 && st != 404 && (!*why || !**why)) *why = "Drive didn't delete the file";
  return st == 200 || st == 404 ? 0 : -1;
}

// ---------- the bytes that go by ----------
void drv_tap(void *u, uint64_t at, const uint8_t *b, size_t n) {
  DrvTap *t = u;
  if (!at) { lv_md5_init(&t->m); t->bad = 0; } // (from its start, the first time or again)
  if (at != t->m.n) t->bad = 1;
  if (!t->bad) lv_md5_add(&t->m, b, n);
}
int drv_tap_says(const DrvTap *t, uint64_t all, const char *path, char hex[33]) {
  if (!t->bad && t->m.n == all) { lv_md5_end(&t->m, hex); return 0; }
  return lv_md5_file(path, hex, &drv_cancel);
}

// ---------- up ----------
static const char *type_of(const char *name) {
  static const char *const t[][2] = {{"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"}, {"gif", "image/gif"}, {"webp", "image/webp"},
                                     {"mp4", "video/mp4"}, {"webm", "video/webm"}, {"csv", "text/csv"}, {"txt", "text/plain"}, {"json", "application/json"}};
  const char *dot = strrchr(name, '.');
  for (int k = 0; dot && k < (int)(sizeof t / sizeof *t); k++) if (!strcasecmp(dot + 1, t[k][0])) return t[k][1];
  return "application/octet-stream";
}
#define EDGE "lewd-vault-7c1e0d5a94b2"
void drv_put_make(DrvPut *p, const char *path, uint64_t size, const char *name, const char *parent, const char *id, int there) {
  memset(p, 0, sizeof *p);
  lv_md5_init(&p->tap.m);
  p->rq = (LvReq){.headers = p->hs, .body_path = path, .body_n = size, .tap = drv_tap, .tap_u = &p->tap};
  p->hs[0] = p->type;
  snprintf(p->id, sizeof p->id, "%s", id);
  if (there) {
    p->rq.method = "PATCH";
    snprintf(p->url, sizeof p->url, "%s/%s?uploadType=media&fields=id,md5Checksum", drv_upload, id);
    snprintf(p->type, sizeof p->type, "Content-Type: %s", type_of(name));
    return;
  }
  char ne[600], as[96] = "";
  drv_json_esc(name, ne, sizeof ne);
  if (id[0]) snprintf(as, sizeof as, "\"id\":\"%s\",", id);
  p->rq.method = "POST";
  snprintf(p->url, sizeof p->url, "%s?uploadType=multipart&fields=id,md5Checksum", drv_upload);
  snprintf(p->type, sizeof p->type, "Content-Type: multipart/related; boundary=" EDGE);
  snprintf(p->head, sizeof p->head, "--" EDGE "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n{%s\"name\":\"%s\",\"parents\":[\"%s\"]}\r\n"
           "--" EDGE "\r\nContent-Type: %s\r\n\r\n", as, ne, parent, type_of(name));
  snprintf(p->tail, sizeof p->tail, "\r\n--" EDGE "--");
  p->rq.body = p->head; p->rq.body_len = strlen(p->head);
  p->rq.tail = p->tail; p->rq.tail_len = strlen(p->tail);
}
static int md5_there(const char *id, char id_out[80], char md5_out[33], const char **why) {
  DrvFile *f = malloc(sizeof *f);
  if (!f) { *why = NO_MEM; return -1; }
  const int r = drv_about(id, f, why);
  if (r == 0) { if (id_out != id) snprintf(id_out, 80, "%s", id); snprintf(md5_out, 33, "%.32s", f->md5); }
  else if (r == 1) *why = NOT_KEPT;
  free(f);
  return r == 0 ? 0 : -1;
}
// (what an upload that went through answers)
static int took(const char *id, const uint8_t *b, size_t n, char id_out[80], char md5_out[33], const char **why) {
  Json j;
  char md5[40] = "";
  id_out[0] = 0;
  if (b && n && json_parse(&j, (const char *)b, n) == 0) { json_gs(&j, 0, "id", id_out, 80); json_gs(&j, 0, "md5Checksum", md5, sizeof md5); json_free(&j); }
  if (id_out[0] && md5[0]) { snprintf(md5_out, 33, "%.32s", md5); return 0; }
  if (id_out[0] || id[0]) { char was[80]; snprintf(was, sizeof was, "%s", id_out[0] ? id_out : id); return md5_there(was, id_out, md5_out, why); }
  *why = "Drive didn't say what it made of the file";
  return -1;
}
int drv_put_took(const DrvPut *p, int st, const uint8_t *b, size_t n, char id_out[80], char md5_out[33], const char **why) {
  if (st == 409 && p->id[0]) return md5_there(p->id, id_out, md5_out, why); // (it's there: an earlier try went through, only its answer was lost)
  if (st == 200 || st == 201) return took(p->id, b, n, id_out, md5_out, why);
  if (!*why || !**why) *why = "Drive didn't take the file";
  return -1;
}
// (a big one's session begun: 0; 1: it's there already; -1)
static int session_new(DrvUp *u, const char **why) {
  char ne[600], as[96] = "", meta[900], url[600], len[64];
  drv_json_esc(u->name, ne, sizeof ne);
  if (u->id[0]) snprintf(as, sizeof as, "\"id\":\"%s\",", u->id);
  if (u->there) { snprintf(meta, sizeof meta, "{}"); snprintf(url, sizeof url, "%s/%s?uploadType=resumable&fields=id,md5Checksum", drv_upload, u->id); }
  else { snprintf(meta, sizeof meta, "{%s\"name\":\"%s\",\"parents\":[\"%s\"]}", as, ne, u->parent); snprintf(url, sizeof url, "%s?uploadType=resumable&fields=id,md5Checksum", drv_upload); }
  snprintf(len, sizeof len, "X-Upload-Content-Length: %lld", (long long)u->size);
  const char *hs[] = {JSON_BODY[0], len, NULL};
  const LvReq rq = {.method = u->there ? "PATCH" : "POST", .headers = hs, .body = meta, .body_len = strlen(meta), .location = u->session, .location_cap = sizeof u->session};
  uint8_t *o = NULL;
  size_t n;
  const int st = drv_call(url, &rq, &o, &n, why);
  free(o);
  if (st == 409 && u->id[0] && !u->there) { u->session[0] = 0; return 1; }
  if (st == 200 && u->session[0]) { if (u->noted) u->noted(u->u, u->session); return 0; }
  u->session[0] = 0;
  if (!*why || !**why) *why = "Drive didn't take the file";
  return -1;
}
static int up_big(DrvUp *u, DrvTap *tap, const char **why) {
  const uint64_t all = (uint64_t)u->size;
  uint64_t at = 0, best = 0;
  int tries = 0, anew = 0, fresh = 0, stuck = 0, ask = u->session[0] != 0, r = -1; // (ask: how much of it Drive has isn't known)
  uint8_t *o = NULL;
  size_t n = 0;
  DrvTap before = *tap;
  drive.frac = 0; drive.at = drive.n = 0; drive.all = (int64_t)all;
  while (!drv_cancel) {
    free(o); o = NULL;
    if (!u->session[0]) {
      const int q = session_new(u, why);
      if (q < 0) break;
      if (q == 1) { r = md5_there(u->id, u->id, u->md5, why); break; }
      at = 0; ask = 0;
    }
    char range[96], auth[AUTH];
    const char *h1[] = {range, NULL}, *h2[8];
    int64_t has = 0;
    const uint64_t piece = ask ? 0 : all - at < CHUNK ? all - at : CHUNK;
    LvReq put = {.method = "PUT", .headers = h1, .took = &has};
    if (ask || !all) snprintf(range, sizeof range, "Content-Range: bytes */%llu", (unsigned long long)all);
    else {
      snprintf(range, sizeof range, "Content-Range: bytes %llu-%llu/%llu", (unsigned long long)at, (unsigned long long)(at + piece - 1), (unsigned long long)all);
      put.body_path = u->path; put.body_off = at; put.body_n = piece; put.tap = drv_tap; put.tap_u = tap;
      before = *tap;
    }
    drive.at = (int64_t)at;
    if (drv_refresh(why) != 0) break;
    const LvReq rq = drv_signed(&put, h2, auth);
    const int st = lv_http_req(drv_http, u->session, &rq, &o, &n, 1 << 20, &drv_cancel, why);
    drv_answered(st, o, why);
    LOG("drive: %s: %s: %d, %lld there%s%s\n", u->name, range, st, (long long)has, st < 0 ? ", passing: " : "", st < 0 ? drv_passing(st, o) ? "yes" : *why ? *why : "?" : "");
    if (st == 200 || st == 201) { char id[80]; r = took(u->id, o, n, id, u->md5, why); if (r == 0) snprintf(u->id, sizeof u->id, "%s", id); break; }
    if (st == 308) {
      const uint64_t have = has > 0 && (uint64_t)has <= all ? (uint64_t)has : 0;
      if (have != tap->m.n && !before.bad && have == before.m.n) *tap = before;
      if (have != tap->m.n) tap->bad = 1; // (read from the card again at the end, then)
      at = have; ask = 0;
      if (at > best) { best = at; tries = stuck = 0; } else if (++stuck > 6) { *why = "Drive takes no more of the file"; break; }
      continue;
    }
    if (st == 401 && fresh++ < 3) { drv_token_over(); if (!ask) *tap = before; continue; }
    if (drv_is_full(st, o)) break;
    if (st >= 400 && st < 500 && !drv_passing(st, o)) { // (that session's over: another one, from the start)
      u->session[0] = 0;
      if (u->noted) u->noted(u->u, "");
      if (anew++ >= 2 || st == 403) { *why = "Drive broke the upload off"; break; }
      lv_md5_init(&tap->m); tap->bad = 0;
      best = 0;
      continue;
    }
    if (!drv_wait(st, o, &tries)) { if (!*why || !**why) *why = "The upload was cut off"; break; }
    if (!ask) *tap = before;
    ask = 1;
  }
  free(o);
  drive.all = 0;
  return r;
}
int drv_up(DrvUp *u, const char **why) {
  for (int go = 0; go < 2; go++) {
    DrvTap tap = {.bad = 0};
    char own[33];
    int r;
    lv_md5_init(&tap.m);
    if (u->size > 0 && u->size <= SMALL) {
      DrvPut *p = malloc(sizeof *p);
      if (!p) { *why = NO_MEM; return -1; }
      uint8_t *o = NULL;
      size_t n = 0;
      char id[80];
      drv_put_make(p, u->path, (uint64_t)u->size, u->name, u->parent, u->id, u->there);
      const int st = drv_call(p->url, &p->rq, &o, &n, why);
      r = st < 0 ? -1 : drv_put_took(p, st, o, n, id, u->md5, why);
      if (r == 0) snprintf(u->id, sizeof u->id, "%s", id);
      tap = p->tap;
      free(o);
      free(p);
    } else r = up_big(u, &tap, why);
    if (r != 0) return -1;
    if (drv_tap_says(&tap, (uint64_t)u->size, u->path, own) != 0) { *why = drv_cancel ? "Stopped" : "The file couldn't be read"; return -1; }
    if (!strcmp(own, u->md5)) return 0;
    // (one from an earlier try, before the file was changed; or it was as it went up; or it got there broken: over that one)
    LOG("drive: %s isn't there as it is here (%s, %s)\n", u->name, u->md5, own);
    u->there = 1;
    u->session[0] = 0;
    if (u->noted) u->noted(u->u, "");
    struct stat st;
    if (stat(u->path, &st) != 0) break;
    u->size = st.st_size;
  }
  *why = "It didn't arrive whole";
  return -1;
}

// ---------- down ----------
// (a 403 for a file's bytes says why only when they're asked for as text: 1 too fast, 2 it's one Drive takes for harmful, 3 it goes now, 0 it's something else)
static int why_not(const char *url, const char **why) {
  static const char *const hs[] = {"Range: bytes=0-0", NULL};
  const LvReq rq = {.headers = hs};
  uint8_t *o = NULL;
  size_t n = 0;
  char auth[AUTH];
  const char *h2[8];
  const LvReq r2 = drv_signed(&rq, h2, auth);
  const int st = lv_http_req(drv_http, url, &r2, &o, &n, 1 << 16, &drv_cancel, why);
  const int r = st == 200 || st == 206 ? 3 : drv_too_fast(st, o) ? 1 : st == 403 && o && strstr((char *)o, "cannotDownloadAbusiveFile") ? 2 : 0;
  free(o);
  return r;
}
int drv_down(const char *id, const char *to, int64_t size, char md5[33], const char **why) {
  char url[360], auth[AUTH], own[33];
  const char *hs[8];
  int tries = 0, goes = 0, fresh = 0, abuse = 0, r = -1;
  struct stat f0;
  size_t n = 0;
  DrvTap tap = {.bad = 0};
  DrvFile *f = malloc(sizeof *f);
  if (!f) { *why = NO_MEM; return -1; }
  lv_md5_init(&tap.m);
  if (stat(to, &f0) == 0) { if (size > 0 && f0.st_size <= size) n = (size_t)f0.st_size; else remove(to); }
  drive.frac = 0; drive.at = 0; drive.n = size; drive.all = size > SMALL ? size : 0;
  while (!drv_cancel) {
    int st = 200;
    if (!size || (int64_t)n < size) {
      if (drv_refresh(why) != 0) break;
      snprintf(url, sizeof url, "%s/%s?alt=media%s", drv_files, id, abuse ? "&acknowledgeAbuse=true" : "");
      const LvReq want = {.tap = drv_tap, .tap_u = &tap}, rq = drv_signed(&want, hs, auth);
      st = lv_http_req_file(drv_http, url, &rq, to, &n, &drv_cancel, &drive.frac, why); // (what came of it stays, for the next try)
      drv_answered(st, NULL, why);
    }
    if (drv_cancel) break;
    int other = st == -2;
    if (st == 200) {
      if (drv_tap_says(&tap, n, to, own) != 0) { *why = "It couldn't be read back from the card"; break; }
      if (!md5[0] || !strcmp(own, md5)) { strcpy(md5, own); r = 0; break; }
      other = 1;
    }
    if (other) { // (another one by now, or it came broken: what does Drive say it is?)
      const int a = drv_about(id, f, why);
      if (a < 0) break;
      if (a == 1) { r = 1; break; }
      if (st == 200 && !strcmp(f->md5, own)) { strcpy(md5, own); r = 0; break; }
      if (++goes > 2) { *why = "It keeps arriving broken"; break; }
      snprintf(md5, 33, "%.32s", f->md5);
      size = f->size;
      drive.n = size; drive.all = size > SMALL ? size : 0;
      remove(to);
      n = 0;
      lv_md5_init(&tap.m); tap.bad = 0;
      continue;
    }
    if (st == 404) { r = 1; break; }
    if (st == 401 && fresh++ < 3) { drv_token_over(); continue; }
    if (st == 403) {
      const int w = why_not(url, why);
      if (w == 2 && !abuse) { abuse = 1; continue; } // (it's the vault's own: it's wanted all the same)
      if (w == 0) { *why = "Drive doesn't give this file out"; break; }
      st = 429;
    }
    if (!drv_wait(st, NULL, &tries)) break;
  }
  free(f);
  drive.all = 0;
  if (r < 0 && !drv_cancel && (!*why || !**why)) *why = "The download was cut off";
  return r;
}
