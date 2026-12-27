// Google Drive on the Vita (drive.h): the account and the calls to Google. The files in Drive are drive_files.c, the vault
// kept in step with them drive_sync.c.
//
// The sign-in is the one Google offers to devices without a keyboard: the Vita shows a short code and a QR code, you open
// google.com/device on a phone (the QR code), type the code and allow it; the Vita then gets its own token. It asks for
// drive.file: only the files that Lewd Vault made.
//
// The key: drive.file lets a key see the files made by its own Google Cloud project, so the Vita needs a client of the PC's
// project; Google's device sign-in takes only "TVs and Limited Input devices" clients, so it's that kind (docs/GUIDE.md).
// Everyone puts in their own: no build carries one. It's in ux0:data/LWDV00001/drive/account.txt with the sign-in, never in
// a vault.
#include "drive_in.h"
#include "favmerge.h"
#include "lvcrypt.h"
#include "threads.h"
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define SCOPE "https://www.googleapis.com/auth/drive.file"
// Google's addresses (a debug build can be pointed at a stand-in: debug_drive.txt, tests/drive_mock.py)
static char DEVICE_URL[200] = "https://oauth2.googleapis.com/device/code", TOKEN_URL[200] = "https://oauth2.googleapis.com/token",
            REVOKE_URL[200] = "https://oauth2.googleapis.com/revoke";
char drv_files[200] = "https://www.googleapis.com/drive/v3/files", drv_upload[200] = "https://www.googleapis.com/upload/drive/v3/files";

DriveStatus drive;
volatile int drive_side_busy;
static struct { char id[160], secret[80], refresh[300], last[40]; long long since; } acct; // (since: when it was signed in)
static char token[2100];
static uint64_t token_until;
volatile int drv_cancel;
int drv_patience;
static pthread_mutex_t amx = PTHREAD_MUTEX_INITIALIZER; // (acct, token)
LvHttp *drv_http;
// (its files give way to a video being watched)
static void http_ready(void) { if (!drv_http && (drv_http = lv_http_new())) lv_http_set_later(drv_http, 1); }
#define AGENT "User-Agent: LewdVault/1.0 (PS Vita; gzip)" // (Google compresses its lists only for an app that says so in its name)

uint64_t drv_now(void) { return sceKernelGetProcessTimeWide(); }
static pthread_mutex_t txmx = PTHREAD_MUTEX_INITIALIZER; // (drive.message and drive.file: the screen's thread shows them as they change)
void drv_text(char *to, size_t cap, const char *f, ...) {
  va_list a;
  va_start(a, f);
  pthread_mutex_lock(&txmx);
  vsnprintf(to, cap, f, a);
  pthread_mutex_unlock(&txmx);
  va_end(a);
}
int drive_sign_is(char code[32], char url[128], int *left, char message[300]) {
  pthread_mutex_lock(&txmx); // (all_new: nothing's emptied under it)
  const int st = flag_get(drive.state);
  code[0] = url[0] = 0;
  *left = 0;
  if (st == DRV_CODE) {
    memcpy(code, drive.user_code, sizeof drive.user_code);
    memcpy(url, drive.url, sizeof drive.url);
    const uint64_t now = drv_now();
    *left = drive.code_until > now ? (int)((drive.code_until - now) / 1000000) : 0;
  }
  memcpy(message, drive.message, sizeof drive.message);
  pthread_mutex_unlock(&txmx);
  return st;
}
int drive_said(char message[300], char file[200]) {
  if (pthread_mutex_trylock(&txmx) != 0) return 0; // (never waited for: the next frame has it)
  if (message) memcpy(message, drive.message, sizeof drive.message);
  if (file) memcpy(file, drive.file, sizeof drive.file);
  pthread_mutex_unlock(&txmx);
  return 1;
}
// (what's said last: whoever sees it so sees all that was written before)
void drv_now_is(int state) { flag_set(drive.state, state); }
static DriveFail fails[DRIVE_FAILS]; // (under txmx)
static int nfails;
void drv_failed(const char *path, const char *why) {
  pthread_mutex_lock(&txmx);
  if (nfails < DRIVE_FAILS) {
    snprintf(fails[nfails].path, sizeof fails->path, "%s", path);
    snprintf(fails[nfails++].why, sizeof fails->why, "%s", why);
  }
  drive.failed++;
  pthread_mutex_unlock(&txmx);
}
void drv_first_failed(char why[100]) { pthread_mutex_lock(&txmx); snprintf(why, sizeof fails->why, "%s", nfails ? fails[0].why : ""); pthread_mutex_unlock(&txmx); }
int drive_fails(DriveFail f[DRIVE_FAILS]) {
  if (pthread_mutex_trylock(&txmx) != 0) return -1;
  const int n = nfails;
  memcpy(f, fails, sizeof fails);
  pthread_mutex_unlock(&txmx);
  return n;
}
static void all_new(void) { pthread_mutex_lock(&txmx); nfails = 0; memset((void *)&drive, 0, sizeof drive); pthread_mutex_unlock(&txmx); }
void drv_rest(int ms) { for (; ms > 0 && !drv_cancel; ms -= 50) sceKernelDelayThread(ms < 50 ? (unsigned)ms * 1000 : 50000); }

// (one written whole beside a file takes its place; and, before it's read, where the power went in between)
void drv_put_over(const char *part, const char *to) { sceIoRemove(to); sceIoRename(part, to); }
void drv_put_mend(const char *part, const char *to) { struct stat st; if (stat(to, &st) != 0) sceIoRename(part, to); }

// ---------- the account ----------
static void save_account(void) {
  sceIoMkdir(DIRP, 0777);
  FILE *f = fopen(DIRP "/account.txt.part", "w");
  if (!f) return;
  fprintf(f, "%s\n%s\n%s\n%s\n%lld\n", acct.id, acct.secret, acct.refresh, acct.last, acct.since);
  int ok = !ferror(f);
  ok &= fclose(f) == 0;
  if (ok) drv_put_over(DIRP "/account.txt.part", DIRP "/account.txt"); else sceIoRemove(DIRP "/account.txt.part");
}
static void line(FILE *f, char *out, size_t cap) {
  out[0] = 0;
  if (!fgets(out, (int)cap, f)) return;
  out[strcspn(out, "\r\n")] = 0;
}
void drive_load(void) {
#ifdef LV_DEBUG
  FILE *dbg = fopen("ux0:data/LWDV00001/debug_drive.txt", "r");
  if (dbg) {
    char base[150] = "";
    line(dbg, base, sizeof base);
    fclose(dbg);
    if (base[0]) {
      snprintf(DEVICE_URL, sizeof DEVICE_URL, "%s/device/code", base);
      snprintf(TOKEN_URL, sizeof TOKEN_URL, "%s/token", base);
      snprintf(REVOKE_URL, sizeof REVOKE_URL, "%s/revoke", base);
      snprintf(drv_files, sizeof drv_files, "%s/drive/v3/files", base);
      snprintf(drv_upload, sizeof drv_upload, "%s/upload/drive/v3/files", base);
    }
  }
#endif
  drv_folders_load();
  drv_put_mend(DIRP "/account.txt.part", DIRP "/account.txt");
  FILE *f = fopen(DIRP "/account.txt", "r");
  if (f) {
    line(f, acct.id, sizeof acct.id);
    line(f, acct.secret, sizeof acct.secret);
    line(f, acct.refresh, sizeof acct.refresh);
    line(f, acct.last, sizeof acct.last);
    char t[32];
    line(f, t, sizeof t);
    acct.since = atoll(t);
    fclose(f);
  }
  // (or a key put on the card by hand: ux0:data/LWDV00001/google.txt, its two words or the file that Google offers)
  if (!acct.id[0] && (f = fopen("ux0:data/LWDV00001/google.txt", "r"))) {
    char t[4000];
    t[fread(t, 1, sizeof t - 1, f)] = 0;
    fclose(f);
    const char *why = drive_key_from(t);
    if (why) drv_say("google.txt: %s", why);
  }
}
int drive_has_key(void) { return acct.id[0] != 0; }
int drive_signed_in(void) { return acct.refresh[0] != 0; }
const char *drive_key_id(void) { return acct.id; }
const char *drive_last_sync(void) { return acct.last; }
#define ID_END ".apps.googleusercontent.com"
int drive_key_like(const char *id) {
  const size_t n = strlen(id), e = sizeof ID_END - 1;
  return n > e + 8 && n < sizeof acct.id && !strcasecmp(id + n - e, ID_END) && strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == n;
}
// (Its words, whatever stands round them: a list of two, Google's file, or one copied with its label. The ID's known by its end, the
//  secret by its beginning or its name; an old secret begins with nothing special: it's the other one of two)
const char *drive_key_from(const char *text) {
  static const char ROUND[] = " \t\r\n\"',;<>\xEF\xBB\xBF";
  char w[200], name[40] = "", id[sizeof acct.id] = "", secret[sizeof acct.secret] = "", other[sizeof acct.secret] = "";
  for (const char *p = text; *(p += strspn(p, ROUND)); ) {
    const size_t n = strcspn(p, ROUND);
    snprintf(w, sizeof w, "%.*s", n < sizeof w ? (int)n : 0, p); // (longer than any key: none)
    p += n;
    if (drive_key_like(w)) snprintf(id, sizeof id, "%s", w);
    else if (n < sizeof secret && (!strncmp(w, "GOCSPX-", 7) || (!strcmp(name, "client_secret") && n >= 8))) snprintf(secret, sizeof secret, "%s", w);
    else if (n < sizeof other && n >= 20) snprintf(other, sizeof other, "%s", w);
    if (strspn(w, ":={}[]") != strlen(w)) snprintf(name, sizeof name, "%.39s", w);
  }
  if (!secret[0] && !strchr(text, '{')) strcpy(secret, other);
  if (!id[0]) return "There's no Client ID in it: that ends with " ID_END;
  if (!secret[0]) return "The Client secret is missing: Google shows it beside the Client ID";
  if (drive.state == DRV_SYNCING && !drive.signing) return "A sync is running: stop it first";
  pthread_mutex_lock(&amx);
  if (strcmp(acct.id, id)) { acct.refresh[0] = 0; acct.since = 0; } // (another key: signed out)
  strcpy(acct.id, id);
  strcpy(acct.secret, secret);
  token[0] = 0;
  save_account();
  pthread_mutex_unlock(&amx);
  return NULL;
}
void drive_cancel(void) { drv_cancel = 1; }
int drive_stopping(void) { return drv_cancel; }

// ---------- small pieces ----------
static void form_add(char *o, size_t cap, const char *k, const char *v) {
  size_t n = strlen(o);
  n += snprintf(o + n, n < cap ? cap - n : 0, "%s%s=", n ? "&" : "", k);
  for (const unsigned char *p = (const unsigned char *)v; *p && n + 4 < cap; p++) {
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("-_.~", *p)) o[n++] = *p;
    else n += snprintf(o + n, cap - n, "%%%02X", *p);
  }
  o[n < cap ? n : cap - 1] = 0;
}
void drv_url_enc(const char *v, char *o, size_t cap) { // (cut short at a whole letter)
  size_t n = 0;
  o[0] = 0;
  for (const unsigned char *p = (const unsigned char *)v; *p && n + 4 < cap; p++) {
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("-_.~", *p)) o[n++] = (char)*p;
    else n += (size_t)snprintf(o + n, cap - n, "%%%02X", *p);
  }
  o[n] = 0;
}
void drv_json_esc(const char *s, char *o, size_t cap) {
  size_t n = 0;
  for (; *s && n + 7 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { o[n++] = '\\'; o[n++] = c; }
    else if (c < 32) n += snprintf(o + n, cap - n, "\\u%04x", c);
    else o[n++] = c;
  }
  o[n] = 0;
}

// ---------- Google's answers ----------
static int post_form(const char *url, const char *form, Json *j, uint8_t **raw, const char **why) {
  static const char *const hs[] = {"Content-Type: application/x-www-form-urlencoded", NULL};
  LvReq rq = {.method = "POST", .headers = hs, .body = form, .body_len = strlen(form)};
  size_t n;
  int st = lv_http_req(drv_http, url, &rq, raw, &n, 1 << 20, &drv_cancel, why);
  if (st < 0) return st;
  if (json_parse(j, (const char *)*raw, n) != 0) { free(*raw); *raw = NULL; return -1; }
  return st;
}

// ---------- patience ----------
// How long this job puts up with Google being too busy, or with no Wi-Fi: it's used up by waiting, and comes back a little with
// everything that goes through. So a sync outlasts the Wi-Fi's gone for some minutes, and one that gets nowhere comes to its end
static int patient; // (ms: all of it)
void drv_patient(int ms) { patient = drv_patience = ms; }
static void went(void) { drv_patience = drv_patience + 5000 < patient ? drv_patience + 5000 : patient; }
int drv_too_fast(int st, const uint8_t *b) { return st == 429 || (st == 403 && b && strstr((const char *)b, "ateLimitExceeded")); }
int drv_is_full(int st, const uint8_t *b) { return st == 403 && b && strstr((const char *)b, "storageQuotaExceeded"); }
int drv_passing(int st, const uint8_t *b) { return st < 0 ? lv_http_passing(drv_http) : st == 408 || st >= 500 || drv_too_fast(st, b); }
int drv_wait(int st, const uint8_t *b, int *tries) {
  if (drv_cancel || !drv_passing(st, b)) return 0;
  if (!lv_net_online()) {
    char said[sizeof drive.message];
    pthread_mutex_lock(&txmx);
    memcpy(said, drive.message, sizeof said);
    pthread_mutex_unlock(&txmx);
    drv_say("Waiting for the Wi-Fi…");
    while (!lv_net_online() && drv_patience > 0 && !drv_cancel) { drv_rest(500); drv_patience -= 500; }
    drv_say("%s", said);
    return !drv_cancel && lv_net_online();
  }
  if (*tries >= 6 || drv_patience <= 0) return 0;
  // (1, 2, 4… 32 s, each a little longer than that by chance: several Vitas that were turned down together don't come back together.
  //  A connection that broke is made again at once, the first time)
  const int ms = st < 0 && !*tries ? 200 : (1000 << *tries) + (int)(drv_now() % 1000) * (1 << *tries) / 3;
  ++*tries;
  drv_rest(ms);
  drv_patience -= ms;
  return !drv_cancel;
}

// ---------- calls ----------
// A fresh token from the sign-in (they last an hour)
int drv_refresh(const char **why) {
  if (!acct.refresh[0]) { *why = "Sign in to Google Drive first"; return -1; }
  for (int tries = 0;;) {
    pthread_mutex_lock(&amx);
    if (token[0] && drv_now() < token_until) { pthread_mutex_unlock(&amx); return 0; }
    char form[1200] = "";
    form_add(form, sizeof form, "client_id", acct.id);
    form_add(form, sizeof form, "client_secret", acct.secret);
    form_add(form, sizeof form, "refresh_token", acct.refresh);
    form_add(form, sizeof form, "grant_type", "refresh_token");
    pthread_mutex_unlock(&amx);
    Json j;
    uint8_t *raw = NULL;
    char t[2100] = "", err[64] = "";
    double life = 0;
    int st = post_form(TOKEN_URL, form, &j, &raw, why);
    if (raw) {
      if (drv_too_fast(st, raw)) st = 429;
      json_gs(&j, 0, "access_token", t, sizeof t);
      json_gs(&j, 0, "error", err, sizeof err);
      life = json_gn(&j, 0, "expires_in");
      json_free(&j);
      free(raw);
    }
    if (t[0]) {
      pthread_mutex_lock(&amx);
      snprintf(token, sizeof token, "%s", t);
      token_until = drv_now() + (uint64_t)((life > 120 ? life - 60 : 60) * 1000000.0);
      pthread_mutex_unlock(&amx);
      return 0;
    }
    if (!strcmp(err, "invalid_grant")) {
      pthread_mutex_lock(&amx);
      const long long old = (long long)time(NULL) - acct.since;
      *why = acct.since && old > 6 * 86400 + 72000 && old < 9 * 86400 ? SIGNED_OUT_WEEK : SIGNED_OUT;
      acct.refresh[0] = 0;
      acct.since = 0;
      save_account();
      pthread_mutex_unlock(&amx);
      return -1;
    }
    if (!strcmp(err, "invalid_client") || !strcmp(err, "deleted_client") || !strcmp(err, "unauthorized_client")) { *why = NO_KEY; return -1; }
    if (drv_wait(st, NULL, &tries)) continue;
    if (err[0]) *why = "Google refused the key: check it";
    else if (!*why || !**why) *why = "No answer from Google";
    return -1;
  }
}
LvReq drv_signed(const LvReq *rq, const char **hs, char *auth) {
  pthread_mutex_lock(&amx);
  snprintf(auth, AUTH, "Authorization: Bearer %s", token);
  pthread_mutex_unlock(&amx);
  int k = 0;
  hs[k++] = auth;
  hs[k++] = AGENT;
  for (const char *const *x = rq ? rq->headers : NULL; x && *x && k < 7; x++) hs[k++] = *x;
  hs[k] = NULL;
  LvReq r = rq ? *rq : (LvReq){0};
  r.headers = hs;
  return r;
}
void drv_token_over(void) { pthread_mutex_lock(&amx); token[0] = 0; pthread_mutex_unlock(&amx); }
void drv_answered(int st, const uint8_t *b, const char **why) {
  if (st >= 200 && st < 400) went();
  else if (drv_is_full(st, b)) *why = FULL;
  else if (st == 403 && b && (strstr((const char *)b, "accessNotConfigured") || strstr((const char *)b, "SERVICE_DISABLED"))) *why = NOT_ON;
}
// A call to Drive with the token (a fresh one if it's turned down), as often as it takes and there's patience for
int drv_call(const char *url, const LvReq *rq, uint8_t **out, size_t *n, const char **why) {
  for (int tries = 0, fresh = 0;;) {
    *out = NULL; *n = 0;
    if (drv_refresh(why) != 0) return -1;
    char auth[AUTH];
    const char *hs[8];
    const LvReq r = drv_signed(rq, hs, auth);
    const int st = lv_http_req(drv_http, url, &r, out, n, 64u << 20, &drv_cancel, why);
    if (st == 401 && fresh++ < 3) { free(*out); drv_token_over(); continue; }
    uint8_t *const b = *out;
    *out = NULL;
    if (drv_wait(st, b, &tries)) { free(b); continue; }
    *out = b;
    drv_answered(st, b, why);
    return st;
  }
}
int drv_call_json(const char *url, const LvReq *rq, Json *j, uint8_t **raw, const char **why) {
  size_t n = 0;
  const int st = drv_call(url, rq, raw, &n, why);
  if (st < 200 || st >= 300) { free(*raw); *raw = NULL; return st < 0 ? -1 : -st; }
  if (json_parse(j, (const char *)*raw, n) != 0) { free(*raw); *raw = NULL; *why = "Drive's answer couldn't be read"; return -1; }
  return 0;
}

// ---------- signing in: the device code ----------
static void *sign_in_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 2); // (off the drawing thread's core)
  (void)arg;
  http_ready();
  const char *why = NULL;
  char form[600] = "", id[sizeof acct.id], secret[sizeof acct.secret];
  pthread_mutex_lock(&amx); // (another one may be put in meanwhile)
  strcpy(id, acct.id); strcpy(secret, acct.secret);
  pthread_mutex_unlock(&amx);
  form_add(form, sizeof form, "client_id", id);
  form_add(form, sizeof form, "scope", SCOPE);
  Json j;
  uint8_t *raw = NULL;
  int st = post_form(DEVICE_URL, form, &j, &raw, &why);
  if (st != 200) {
    char e[80] = "", more[300] = "";
    if (raw) { json_gs(&j, 0, "error", e, sizeof e); json_gs(&j, 0, "error_description", more, sizeof more); json_free(&j); free(raw); }
    const int kind = strstr(more, "TVs and Limited") || !strcmp(e, "unauthorized_client") || !strcmp(e, "invalid_scope");
    drv_say("%s", kind ? "This key is of another kind. It has to be one for “TVs and Limited Input devices”"
                : !strcmp(e, "invalid_client") || !strcmp(e, "deleted_client") ? "Google doesn't know this key: check the Client ID"
                : why && *why ? why : "No answer from Google");
    drv_now_is(DRV_FAILED);
    return NULL;
  }
  char device[300];
  json_gs(&j, 0, "device_code", device, sizeof device);
  json_gs(&j, 0, "user_code", drive.user_code, sizeof drive.user_code);
  json_gs(&j, 0, "verification_url", drive.url, sizeof drive.url);
  if (!drive.url[0]) json_gs(&j, 0, "verification_uri", drive.url, sizeof drive.url);
  double life = json_gn(&j, 0, "expires_in"), every = json_gn(&j, 0, "interval");
  json_free(&j);
  free(raw);
  if (every < 5) every = 5;
  drive.code_until = drv_now() + (uint64_t)((life > 0 ? life : 1800) * 1000000.0);
  drv_now_is(DRV_CODE);
  // asking now and then whether it's been allowed
  while (!drv_cancel && drv_now() < drive.code_until) {
    for (int k = 0; k < (int)(every * 10) && !drv_cancel; k++) sceKernelDelayThread(100000);
    if (drv_cancel) break;
    char f2[1200] = "";
    form_add(f2, sizeof f2, "client_id", id);
    form_add(f2, sizeof f2, "client_secret", secret);
    form_add(f2, sizeof f2, "device_code", device);
    form_add(f2, sizeof f2, "grant_type", "urn:ietf:params:oauth:grant-type:device_code");
    raw = NULL;
    st = post_form(TOKEN_URL, f2, &j, &raw, &why);
    if (!raw) continue; // (no network for a moment)
    char e[64], rt[300], at[2100], scope[400];
    json_gs(&j, 0, "error", e, sizeof e);
    json_gs(&j, 0, "refresh_token", rt, sizeof rt);
    json_gs(&j, 0, "access_token", at, sizeof at);
    json_gs(&j, 0, "scope", scope, sizeof scope);
    double alife = json_gn(&j, 0, "expires_in");
    json_free(&j);
    free(raw);
    if (rt[0] && scope[0] && !strstr(scope, "drive.file")) { drv_say("The files weren't allowed on the phone: try again, and tick the box"); drv_now_is(DRV_FAILED); return NULL; }
    if (rt[0]) {
      pthread_mutex_lock(&amx);
      if (strcmp(id, acct.id)) { pthread_mutex_unlock(&amx); drv_cancel = 1; break; }
      snprintf(acct.refresh, sizeof acct.refresh, "%s", rt);
      snprintf(token, sizeof token, "%s", at);
      token_until = drv_now() + (uint64_t)((alife > 120 ? alife - 60 : 60) * 1000000.0);
      acct.since = (long long)time(NULL);
      save_account();
      pthread_mutex_unlock(&amx);
      drv_say("Signed in to Google Drive");
      drv_now_is(DRV_DONE);
      return NULL;
    }
    if (!strcmp(e, "slow_down")) every += 5;
    else if (!strcmp(e, "access_denied")) { drv_say("It wasn't allowed on the phone"); drv_now_is(DRV_FAILED); return NULL; }
    else if (!strcmp(e, "expired_token")) break;
    else if (!strcmp(e, "invalid_client")) { drv_say("Google doesn't take the client secret: check it"); drv_now_is(DRV_FAILED); return NULL; }
    else if (e[0] && strcmp(e, "authorization_pending")) { drv_say("Google said: %s", e); drv_now_is(DRV_FAILED); return NULL; }
  }
  drv_say("%s", drv_cancel ? "Sign-in stopped" : "The code ran out: try again");
  drv_now_is(DRV_FAILED);
  return NULL;
}
static pthread_t worker;
static int worker_started;
static volatile int worker_done;
static void *(*job_fn)(void *);
static void *job_main(void *arg) {
  void *r = job_fn(arg);
  worker_done = 1;
  return r;
}
static int start_worker(void *(*fn)(void *), void *arg) {
  if (worker_started) { pthread_join(worker, NULL); worker_started = 0; }
  drv_cancel = 0;
  worker_done = 0;
  job_fn = fn;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  worker_started = pthread_create(&worker, &at, job_main, arg) == 0;
  return worker_started ? 0 : -1;
}
void drive_reap(void) {
  if (worker_started && worker_done) { pthread_join(worker, NULL); worker_started = 0; } // (its stack back)
}
void drive_sign_in(void) {
  if (drive.state == DRV_CODE || drive.state == DRV_SYNCING) return;
  all_new();
  drive.signing = 1;
  drv_now_is(DRV_SYNCING); // (busy: until the code is there)
  drv_say("Asking Google for a code…");
  if (start_worker(sign_in_main, NULL) != 0) { drv_say("The sign-in couldn't start"); drv_now_is(DRV_FAILED); }
}
static char gone[400]; // (the sign-in that's over, for Google)
static void out_noted(void) { pthread_mutex_lock(&amx); save_account(); pthread_mutex_unlock(&amx); }
static void *sign_out_main(void *arg) {
  (void)arg;
  out_noted();
  // (Google forgets the sign-in too; with no network it lapses by itself)
  static const char *const hs[] = {"Content-Type: application/x-www-form-urlencoded", NULL};
  LvReq rq = {.method = "POST", .headers = hs, .body = gone, .body_len = strlen(gone)};
  uint8_t *o = NULL;
  size_t n;
  const char *why;
  if (gone[0]) { http_ready(); lv_http_req(drv_http, REVOKE_URL, &rq, &o, &n, 65536, &drv_cancel, &why); }
  free(o);
  memset(gone, 0, sizeof gone);
  __sync_synchronize();
  drive_side_busy = 0;
  return NULL;
}
void drive_sign_out(void) {
  if (drive.state == DRV_CODE || drive.state == DRV_SYNCING || drive_side_busy) return;
  pthread_mutex_lock(&amx);
  gone[0] = 0;
  if (acct.refresh[0]) form_add(gone, sizeof gone, "token", acct.refresh);
  acct.refresh[0] = 0;
  acct.last[0] = 0;
  acct.since = 0;
  token[0] = 0;
  pthread_mutex_unlock(&amx);
  drive_side_busy = 1;
  if (start_worker(sign_out_main, NULL) != 0) { out_noted(); drive_side_busy = 0; }
  drv_say("Signed out of Google Drive");
  drive.ask = 0;
  drv_now_is(DRV_IDLE);
}

// ---------- the Vita's own files in Drive: "Lewd Vault (Vita)" (not in the vault's folder) ----------
// favorites.tsv (two-way Favourites: every Vita signed in to the same Google account shares one list)
// and Test reports/ (the test kit's reports). The vault's format and folder aren't touched.
#define SIDE_FOLDER "Lewd Vault (Vita)"
volatile int drive_favs_state, drive_favs_added, drive_favs_removed, drive_favs_runs, drive_favs_fails;
char drive_favs_msg[160];
static int same_file(const char *a, const char *b) {
  char x[33], y[33];
  return lv_md5_file(a, x, &drv_cancel) == 0 && lv_md5_file(b, y, &drv_cancel) == 0 && !strcmp(x, y);
}
static int side_up(const char *path, const char *name, const char *folder, const char *id, const char **why) { // (over the one with that id, "": a new one)
  struct stat st;
  DrvUp *u = calloc(1, sizeof *u);
  int r = -1;
  if (!u) *why = NO_MEM;
  else if (stat(path, &st) != 0) *why = "The file is gone";
  else {
    u->path = path; u->name = name; u->parent = folder; u->size = st.st_size; u->there = id[0] != 0;
    if (id[0]) snprintf(u->id, sizeof u->id, "%s", id); else drv_new_id(u->id, sizeof u->id);
    r = drv_up(u, why);
  }
  free(u);
  return r;
}
// (none there makes an empty one; one that's there and can't be read makes none: it isn't an empty list)
static int copy_plain(const char *from, const char *to) {
  SceIoStat st;
  FILE *a = lv_fopen_big(from, "rb");
  if (!a && sceIoGetstat(from, &st) >= 0) return -1;
  FILE *b = lv_fopen_big(to, "wb");
  if (!b) { if (a) fclose(a); return -1; }
  char buf[4096];
  size_t n;
  int ok = 1;
  while (a && ok && (n = fread(buf, 1, sizeof buf, a)) > 0) ok = fwrite(buf, 1, n, b) == n;
  if (a) { ok &= !ferror(a); fclose(a); }
  ok &= fclose(b) == 0;
  return ok ? 0 : -1;
}
// Favourites: this Vita's list as it is now (fav_start), Drive's (fav_theirs) and the last agreed one
// (fav_base) made one (fav_merged), which goes up to Drive; the drawing thread then takes it in
// (drive_favs_state 2), folding in what changed here meanwhile. 0, or -1 (*why says).
int drv_favs_work(const char **why) {
  sceIoMkdir(DIRP, 0777);
  if (copy_plain(DRIVE_FAV_LOCAL, DRIVE_FAV_START) != 0) { *why = "The favourites couldn't be read"; return -1; }
  char folder[80] = "", id[80], md5[33] = "";
  if (drv_root(SIDE_FOLDER, folder, 1, why) != 0) return -1;
  if (drv_child(folder, "favorites.tsv", id, sizeof id, why) != 0) return -1;
  sceIoRemove(DIRP "/fav_theirs.tsv");
  const int got = id[0] ? drv_down(id, DIRP "/fav_theirs.tsv", 0, md5, why) : 0;
  if (got < 0) return -1;
  if (got == 1) id[0] = 0; // (gone just now)
  int ad = 0, rm = 0;
  if (lv_favs_merge(DRIVE_FAV_START, DIRP "/fav_theirs.tsv", DRIVE_FAV_BASE, DRIVE_FAV_MERGED, &ad, &rm) != 0) { *why = "The favourites couldn't be put together"; return -1; }
  if (!(id[0] && same_file(DRIVE_FAV_MERGED, DIRP "/fav_theirs.tsv")) && // (Drive's has it all already)
      side_up(DRIVE_FAV_MERGED, "favorites.tsv", folder, id, why) != 0) return -1;
  sceIoRemove(DIRP "/fav_theirs.tsv");
  drive_favs_added = ad; drive_favs_removed = rm;
  return 0;
}
void drv_favs_after(int r, const char *why) {
  drive_favs_runs++;
  if (r != 0) drive_favs_fails++;
  if (r == 0) flag_set(drive_favs_state, 2);
  else { snprintf(drive_favs_msg, sizeof drive_favs_msg, "Favourites with Drive: %s", why && why[0] ? why : "it didn't work"); flag_set(drive_favs_state, 3); }
  LOG("drive favs: %d %s\n", r, why ? why : "");
}
static void *favs_main(void *arg) {
  (void)arg;
  http_ready();
  const char *why = NULL;
  drv_patient(60000);
  if (drive_before && !drive_before()) drv_favs_after(-1, "the last changes couldn't be written to the card"); // (the list on the card first: that's the one sent)
  else drv_favs_after(drv_favs_work(&why), why);
  drv_ids_over();
  __sync_synchronize(); drive_side_busy = 0;
  return NULL;
}
int drive_favs_sync(void) {
  if (!drive_signed_in() || drive.state == DRV_CODE || drive.state == DRV_SYNCING || drive_side_busy || drive_favs_state == 1 || drive_favs_state == 2) return -1;
  drive_side_busy = 1; drive_favs_state = 1;
  if (start_worker(favs_main, NULL) != 0) { drive_side_busy = 0; drive_favs_state = 0; return -1; }
  return 0;
}
// A test kit report into "Lewd Vault (Vita)/Test reports"
static char rep_path[300], rep_name[120];
volatile int drive_report_state; // (0, 1 sending, 2 sent, 3 failed)
static void *report_main(void *arg) {
  (void)arg;
  http_ready();
  const char *why = NULL;
  char folder[80] = "", sub[80], id[80];
  drv_patient(60000);
  int r = drv_root(SIDE_FOLDER, folder, 1, &why);
  if (r == 0) r = drv_child(folder, "Test reports", sub, sizeof sub, &why);
  if (r == 0 && !sub[0]) r = drv_make_folder("Test reports", folder, sub, sizeof sub, &why);
  if (r == 0) r = drv_child(sub, rep_name, id, sizeof id, &why);
  if (r == 0) r = side_up(rep_path, rep_name, sub, id, &why);
  drv_ids_over();
  LOG("drive report %s: %d %s\n", rep_name, r, why ? why : "");
  drive_report_state = r == 0 ? 2 : 3;
  __sync_synchronize(); drive_side_busy = 0;
  return NULL;
}
int drive_send_report(const char *path, const char *name) {
  if (!drive_signed_in() || drive.state == DRV_CODE || drive.state == DRV_SYNCING || drive_side_busy) return -1;
  snprintf(rep_path, sizeof rep_path, "%s", path);
  snprintf(rep_name, sizeof rep_name, "%s", name);
  drive_side_busy = 1; drive_report_state = 1;
  if (start_worker(report_main, NULL) != 0) { drive_side_busy = 0; drive_report_state = 3; return -1; }
  return 0;
}

// ---------- the vault ----------
int (*drive_before)(void);
static void *sync_main(void *arg) {
  (void)arg;
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 2); // (off the drawing thread's core)
  http_ready();
  drv_sync();
  return NULL;
}
int drive_sync(const char *root, const char *folder, int flags, const uint8_t *key) {
  if (drive.state == DRV_CODE || drive.state == DRV_SYNCING || drive_side_busy) return -1;
  all_new();
  snprintf(drv_sync_root, sizeof drv_sync_root, "%s", root);
  snprintf(drv_sync_folder, sizeof drv_sync_folder, "%s", folder);
  drv_sync_flags = flags;
  drive.quiet = (flags & DRIVE_AUTO) != 0;
  drv_sync_has_key = key != NULL;
  if (key) memcpy(drv_sync_key, key, sizeof drv_sync_key);
  drv_now_is(DRV_SYNCING);
  drv_say("Starting…");
  if (start_worker(sync_main, NULL) != 0) { drv_say("The sync couldn't start"); drv_now_is(DRV_FAILED); }
  return 0;
}
void drv_clock(char at[20]) {
  const time_t t = time(NULL);
  struct tm l;
  lv_local_tm(t, &l);
  strftime(at, 20, "%Y-%m-%d %H:%M", &l);
}
void drv_synced_at(void) { // (now)
  char at[20];
  drv_clock(at);
  pthread_mutex_lock(&amx);
  snprintf(acct.last, sizeof acct.last, "%s", at);
  save_account();
  pthread_mutex_unlock(&amx);
}
