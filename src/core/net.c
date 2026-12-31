#include <time.h>
#include "net.h"
#include <curl/curl.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <sys/socket.h>

#define UA "LewdVault/1.0 (PS Vita)"

// curl asks inet_pton whether a host name is an IP address, and takes any non-zero answer for "yes";
// the Vita's C library answers -1 for a name (the system call's error), so curl took every site for
// an address and sent no server name (SNI) in its TLS hello, which sites behind Cloudflare and most
// CDNs refuse. This one answers as POSIX says (1: an address, 0: not one), and being in the app it
// is the one the linker uses. (The Vita has no IPv6: no name is an IPv6 address.)
int inet_pton(int af, const char *src, void *dst) {
  if (af != 2 /* AF_INET */) return 0;
  unsigned char out[4];
  int parts = 0;
  const char *p = src;
  while (parts < 4) {
    if (*p < '0' || *p > '9') return 0;
    unsigned v = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (unsigned)(*p++ - '0'); if (++digits > 3 || v > 255) return 0; }
    out[parts++] = (unsigned char)v;
    if (parts < 4) { if (*p != '.') return 0; p++; }
  }
  if (*p) return 0;
  memcpy(dst, out, 4);
  return 1;
}
static int up;
static char proxy[256], cafile[256] = "app0:certs.bin";

#include <pthread.h>
#ifdef LV_DEBUG
// (app/base.c's log queue: written by a thread of its own, never waiting here for the memory card; the
//  Test kit's frame times were the worse for each line written in place)
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif
static pthread_mutex_t init_mx = PTHREAD_MUTEX_INITIALIZER;
// The certificate list: read once with the Vita's own file calls and kept as bytes (each one's DER
// and the hash of its subject), never as OpenSSL certificates: on a real Vita each certificate
// OpenSSL holds takes a lock, each lock is one of the system's objects, and a process has only so
// many. Holding the whole list (by path, as a blob, or read here and kept) used them all up: the list
// failed part way ("asn1_do_lock: malloc failure", "error adding trust anchors ... 77") and then
// nothing else could have a lock either ("insufficient randomness"). Vita3K has no such limit.
// So each connection's trust store gets a lookup instead (CURLOPT_SSL_CTX_FUNCTION): when a site's
// chain asks for an issuer, the one certificate with that subject is made then (usually one or two
// a connection), held by that connection's store and freed with it. What happened is kept
// (lv_net_ca_status: the log and the test kit's diagnostics).
typedef struct { unsigned long hash; unsigned off, len; } CaEnt;
static uint8_t *ca_der;
static CaEnt *ca_ent;
static int ca_n, ca_bad, ca_tried;
static volatile int ca_made, ca_found, ca_missed; // (certificates made on demand, issuers found, not found)
static char ca_status[200];
static X509_LOOKUP_METHOD *ca_meth;
static pthread_mutex_t ca_mx = PTHREAD_MUTEX_INITIALIZER;
static int b64v(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
// (the lookup: the issuer a chain asks for, made from its bytes and put in the asking store)
static int ca_by_subject(X509_LOOKUP *lu, X509_LOOKUP_TYPE type, X509_NAME *name, X509_OBJECT *ret) {
  if (type != X509_LU_X509 || !name) return 0;
  unsigned long h = X509_NAME_hash(name);
  X509_STORE *st = X509_LOOKUP_get_store(lu);
  int got = 0;
  // (every one with that name goes into the store: two can share a name (a root renewed, an
  //  intermediate cross-signed), and OpenSSL then tries each against the signature)
  for (int k = 0; k < ca_n && st; k++) {
    if (ca_ent[k].hash != h) continue;
    const unsigned char *dp = ca_der + ca_ent[k].off;
    X509 *x = d2i_X509(NULL, &dp, (long)ca_ent[k].len);
    if (!x) continue;
    ca_made++;
    if (X509_NAME_cmp(X509_get_subject_name(x), name) != 0 || !X509_STORE_add_cert(st, x)) { X509_free(x); ERR_clear_error(); continue; }
    // (references: 1 ours, 1 the store's; the first one found also goes in ret, whose reference the
    //  caller keeps and never gives back (as OpenSSL's own lookups arrange it): so that one's let go too)
    if (!got) {
      if (X509_OBJECT_set1_X509(ret, x)) { got = 1; X509_free(x); }
    }
    X509_free(x);
  }
  if (got) ca_found++; else ca_missed++;
  ERR_clear_error();
  return got;
}
static int ca_load(void) {
  pthread_mutex_lock(&ca_mx);
  if (!ca_tried) {
    ca_tried = 1;
    char *pem = NULL;
    size_t got = 0;
    SceUID fd = sceIoOpen(cafile, SCE_O_RDONLY, 0);
    if (fd >= 0) {
      SceOff n = sceIoLseek(fd, 0, SCE_SEEK_END);
      sceIoLseek(fd, 0, SCE_SEEK_SET);
      pem = n > 0 && n < (8 << 20) ? malloc((size_t)n + 1) : NULL;
      while (pem && got < (size_t)n) { int r = sceIoRead(fd, pem + got, (SceSize)((size_t)n - got)); if (r <= 0) break; got += (size_t)r; }
      sceIoClose(fd);
      if (pem) pem[got] = 0;
    }
    if (!pem || !got) snprintf(ca_status, sizeof ca_status, "certificates: %s couldn't be read (%08x)", cafile, (unsigned)fd);
    else if (got > 5 && !memcmp(pem, "LVCA1", 5)) {
      // certs.bin (tools/make-certs.py): kind, subject hash, length, DER; nothing to parse, the bytes kept
      int cap = 0, roots = 0;
      for (size_t at = 5; at + 9 <= got; cap++) { uint32_t len; memcpy(&len, pem + at + 5, 4); at += 9 + len; }
      ca_ent = calloc(cap + 1, sizeof *ca_ent);
      if (ca_ent) {
        ca_der = (uint8_t *)pem; pem = NULL; // (the file is the store of bytes)
        for (size_t at = 5; at + 9 <= got && ca_n < cap;) {
          uint32_t h, len;
          memcpy(&h, ca_der + at + 1, 4); memcpy(&len, ca_der + at + 5, 4);
          if (at + 9 + len > got) break;
          roots += ca_der[at] == 0;
          ca_ent[ca_n].hash = h; ca_ent[ca_n].off = (unsigned)(at + 9); ca_ent[ca_n].len = len;
          ca_n++;
          at += 9 + len;
        }
        ca_meth = X509_LOOKUP_meth_new("lewd vault certificates");
        if (ca_meth) X509_LOOKUP_meth_set_get_by_subject(ca_meth, ca_by_subject);
      }
      snprintf(ca_status, sizeof ca_status, "certificates: %d roots, %d intermediates", roots, ca_n - roots);
    } else {
      int cap = 0;
      for (char *p = pem; (p = strstr(p, "-----BEGIN CERTIFICATE-----")); p += 27) cap++;
      ca_ent = calloc(cap + 1, sizeof *ca_ent);
      ca_der = malloc(got); // (DER is smaller than its base64)
      size_t used = 0;
      unsigned long first_err = 0;
      int first_bad = -1, k = 0;
      for (char *p = pem; ca_ent && ca_der && ca_n < cap && (p = strstr(p, "-----BEGIN CERTIFICATE-----")); k++) {
        p += 27;
        char *e = strstr(p, "-----END CERTIFICATE-----");
        if (!e) break;
        // (base64 to DER, by hand)
        uint8_t *der = ca_der + used;
        size_t dn = 0;
        unsigned acc = 0;
        int bits = 0;
        for (char *q = p; q < e && used + dn < got; q++) {
          int v = b64v((unsigned char)*q);
          if (v < 0) continue;
          acc = (acc << 6) | (unsigned)v;
          bits += 6;
          if (bits >= 8) { bits -= 8; der[dn++] = (uint8_t)(acc >> bits); }
        }
        p = e + 25;
        // (made once, for its subject's hash, and let go at once: one lock at a time)
        const unsigned char *dp = der;
        ERR_clear_error();
        X509 *x = d2i_X509(NULL, &dp, (long)dn);
        if (!x) { ca_bad++; if (first_bad < 0) { first_bad = k; first_err = ERR_peek_error(); } continue; }
        ca_ent[ca_n].hash = X509_NAME_hash(X509_get_subject_name(x));
        X509_free(x);
        ca_ent[ca_n].off = (unsigned)used;
        ca_ent[ca_n].len = (unsigned)dn;
        ca_n++;
        used += dn;
      }
      if (ca_n) {
        ca_meth = X509_LOOKUP_meth_new("lewd vault certificates");
        if (ca_meth) X509_LOOKUP_meth_set_get_by_subject(ca_meth, ca_by_subject);
      }
      if (first_bad >= 0) {
        char eb[120];
        ERR_error_string_n(first_err, eb, sizeof eb);
        snprintf(ca_status, sizeof ca_status, "certificates: %d read, %d not (the first, #%d: %s)", ca_n, ca_bad, first_bad, eb);
      } else snprintf(ca_status, sizeof ca_status, "certificates: all %d read%s", ca_n, ca_meth ? "" : " (no lookup: out of memory)");
    }
    free(pem);
    LOG("%s\n", ca_status);
  }
  pthread_mutex_unlock(&ca_mx);
  return ca_n > 0 && ca_meth ? 0 : -1;
}
const char *lv_net_ca_status(void) {
  ca_load(); // (read now if nothing has asked yet)
  static char full[300];
  snprintf(full, sizeof full, "%s; used: %d found, %d not  ·  %s", ca_status[0] ? ca_status : "certificates: not read", ca_found, ca_missed,
           OpenSSL_version(OPENSSL_VERSION));
  return full;
}
// (each new connection's trust store: the lookup above, nothing made until it's asked)
static CURLcode ca_into_ctx(CURL *c, void *ssl_ctx, void *arg) {
  (void)c; (void)arg;
  X509_STORE *st = SSL_CTX_get_cert_store((SSL_CTX *)ssl_ctx);
  if (!st || !ca_meth || !X509_STORE_add_lookup(st, ca_meth)) return CURLE_SSL_CACERT_BADFILE;
  ERR_clear_error();
  return CURLE_OK;
}
static int net_init_locked(void);
static volatile int base_up;
// The Vita's own network, quickly (its module, sceNetInit, sceNetCtlInit): enough for the online
// light and the Wi-Fi page's server. Once.
int lv_net_base(void) {
  if (base_up) return 0;
  pthread_mutex_lock(&init_mx);
  if (!base_up) {
    sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
    // (sceNetInit's memory: it keeps using it. Two megabytes: the sockets' buffers come from here,
    //  and a video downloaded as it plays has a bigger receive window; the old one megabyte if the
    //  system won't take that)
    static char mem[2 * 1024 * 1024];
    SceNetInitParam p = {mem, sizeof mem, 0};
    int r = sceNetInit(&p);
    if (r < 0 && r != (int)0x80410201) { p.size = sizeof mem / 2; r = sceNetInit(&p); }
    if (r >= 0 || r == (int)0x80410201) { sceNetCtlInit(); base_up = 1; } // (0x80410201: already)
#ifdef LV_DEBUG
    // (debug builds in an emulator behind a proxy: its address, and its authority for HTTPS)
    FILE *f = fopen("ux0:data/LWDV00001/debug_proxy.txt", "r");
    if (f) {
      if (fgets(proxy, sizeof proxy, f)) proxy[strcspn(proxy, "\r\n")] = 0;
      fclose(f);
      snprintf(cafile, sizeof cafile, "ux0:data/LWDV00001/debug_ca.pem");
    }
#endif
  }
  pthread_mutex_unlock(&init_mx);
  return base_up ? 0 : -1;
}
// All of it, with libcurl and OpenSSL (seconds on a cold start): only ever on the threads that fetch,
// the first time one does (perform), never on the drawing thread, and never before anything's fetched
int lv_net_init(void) {
  if (__atomic_load_n(&up, __ATOMIC_ACQUIRE)) return 0;
  if (lv_net_base() < 0) return -1;
  pthread_mutex_lock(&init_mx);
  int r = up ? 0 : net_init_locked();
  pthread_mutex_unlock(&init_mx);
  return r;
}
// ---- what every request shares: the names looked up, the TLS sessions, the cookies ----
// A place been to before needs no lookup then, and a short hello: its certificates aren't sent and gone
// through again (the longest part of it on the Vita). And a page's cookie goes with its file, whichever
// thread asks for that. Not the connections: curl can't have two threads share those (see the lanes)
static CURLSH *share;
static pthread_mutex_t share_mx[CURL_LOCK_DATA_LAST];
static void share_lock(CURL *c, curl_lock_data d, curl_lock_access how, void *u) { (void)c; (void)how; (void)u; pthread_mutex_lock(&share_mx[d]); }
static void share_unlock(CURL *c, curl_lock_data d, void *u) { (void)c; (void)u; pthread_mutex_unlock(&share_mx[d]); }
static int net_init_locked(void) {
  curl_global_init(CURL_GLOBAL_ALL);
  for (int k = 0; k < (int)CURL_LOCK_DATA_LAST; k++) pthread_mutex_init(&share_mx[k], NULL);
  if ((share = curl_share_init())) {
    curl_share_setopt(share, CURLSHOPT_LOCKFUNC, share_lock);
    curl_share_setopt(share, CURLSHOPT_UNLOCKFUNC, share_unlock);
    curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
    curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);
    curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_COOKIE);
  }
  __atomic_store_n(&up, 1, __ATOMIC_RELEASE); // (lv_net_init looks without the lock)
  return 0;
}

// The base started on a thread of its own (loading the module and starting it takes a few hundred ms):
// asked for at the app's start, so the drawing thread never waits for it
static void *net_warm_main(void *arg) { (void)arg; lv_net_base(); return NULL; }
void lv_net_warm(void) {
  static volatile int started;
  if (base_up || started) return;
  started = 1;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 64 * 1024);
  if (pthread_create(&t, &at, net_warm_main, NULL) == 0) pthread_detach(t);
  else started = 0;
}
static volatile int net_gen;
void lv_net_reset(void) { __sync_fetch_and_add(&net_gen, 1); }
int lv_net_online(void) {
  int state = 0;
  if (!base_up) { lv_net_warm(); return 0; } // (not up yet: offline for now, never a wait)
  // (every request asks: the answer kept for a second, not a system call for each one)
  static volatile uint64_t at;
  static volatile int last;
  uint64_t now = sceKernelGetProcessTimeWide();
  if (at && now - at < 1000000) return last;
  int was = last, first = !at, on = sceNetCtlInetGetState(&state) < 0 ? proxy[0] != 0 : state == SCE_NETCTL_STATE_CONNECTED || proxy[0];
  last = on;
  at = now;
  if (on && !was && !first) lv_net_reset(); // (the Wi-Fi's back: the connections from before are gone)
  return on;
}

int lv_net_signal(void) {
  static volatile uint64_t at;
  static volatile int last = -1;
  if (!base_up) return -1;
  const uint64_t now = sceKernelGetProcessTimeWide();
  if (at && now - at < 1000000) return last;
  at = now;
  SceNetCtlInfo i;
  memset(&i, 0, sizeof i);
  return last = sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &i) < 0 || i.rssi_percentage > 100 ? -1 : (int)i.rssi_percentage;
}
volatile unsigned lv_net_in, lv_net_out;

// ---- the lanes: who has which connection ----
// A request goes out on one of these, a thread's only for as long as that takes. The next, whichever
// thread's, is given one that's connected to where it goes already: a new connection costs three round
// trips, and a good while of sums on the Vita. (Before, each thread had handles of its own, up to fifteen in
// all: a picture opened waited for a connection of its own though the grid's were open to the same place.)
enum { LANES = 20, AT_ONCE = 4, HOSTS = 4, OPEN_MOST = 8 };
#define KEEP 60000000ull // (us: a connection nobody uses is closed after a minute, about when the other end does)
typedef struct {
  CURLM *m;            // (its connections are this one's)
  CURL *c[AT_ONCE];
  int gen;             // (net_gen as they were made: older, and they're from before a sleep)
  int busy;            // (a thread's now: all but this is its alone. Under lane_mx, as the rest is when it isn't)
  struct { uint32_t host; uint64_t at; } to[HOSTS]; // (where it has a connection to, and when that was last used)
} Lane;
static Lane lanes[LANES];
static pthread_mutex_t lane_mx = PTHREAD_MUTEX_INITIALIZER;

static uint32_t host_of(const char *url) { // ("https://a.b:1/c": all up to the path, which is what a connection is good for)
  const char *p = strstr(url, "://"), *e = p ? p + 3 + strcspn(p + 3, "/?#") : url + strlen(url);
  uint32_t h = 2166136261u;
  for (const char *x = url; x < e; x++) h = (h ^ (uint32_t)(unsigned char)(*x >= 'A' && *x <= 'Z' ? *x + 32 : *x)) * 16777619u;
  return h ? h : 1;
}
static uint64_t lane_last(const Lane *l) { uint64_t t = 0; for (int k = 0; k < HOSTS; k++) if (l->to[k].at > t) t = l->to[k].at; return t; }
static uint64_t lane_to(const Lane *l, uint32_t host) { for (int k = 0; k < HOSTS; k++) if (l->to[k].host == host) return l->to[k].at; return 0; }
static void lane_note(Lane *l, const char *url) { // (there's a connection to there, used just now)
  uint32_t host = host_of(url);
  int at = 0;
  for (int k = 0; k < HOSTS; k++) { if (l->to[k].host == host) { at = k; break; } if (l->to[k].at < l->to[at].at) at = k; }
  l->to[at].host = host;
  l->to[at].at = sceKernelGetProcessTimeWide();
}
// (let go of, its connections closed. Not under lane_mx: it says goodbye to the other ends)
static void lane_close(Lane *l) {
  for (int k = 0; k < AT_ONCE; k++) { if (l->c[k]) curl_easy_cleanup(l->c[k]); l->c[k] = NULL; }
  if (l->m) curl_multi_cleanup(l->m);
  l->m = NULL;
  memset(l->to, 0, sizeof l->to);
}
static CURL *lane_handle(Lane *l, int k) {
  if (!l->m && (l->m = curl_multi_init())) curl_multi_setopt(l->m, CURLMOPT_MAXCONNECTS, (long)(AT_ONCE + 2));
  if (l->m && !l->c[k] && (l->c[k] = curl_easy_init()) && share) curl_easy_setopt(l->c[k], CURLOPT_SHARE, share);
  return l->m ? l->c[k] : NULL;
}
static int tidier; // (the thread that closes them, there or not)
static void *tidy_main(void *arg);
static Lane *lane_take(const char *url) {
  uint32_t host = host_of(url);
  uint64_t t = sceKernelGetProcessTimeWide(), when = 0;
  Lane *best = NULL;
  int open = 0;
  pthread_mutex_lock(&lane_mx);
  for (int k = 0; k < LANES; k++) {
    Lane *l = &lanes[k];
    if (l->busy) { open++; continue; }
    if (l->gen != net_gen) continue;
    uint64_t at = lane_to(l, host);
    open += lane_last(l) != 0;
    if (at > when && t - at < KEEP) { best = l; when = at; }
  }
  // (none: a lane there is with nothing open, else a new one; with many open, the one unused for longest)
  if (!best) for (int k = 0; k < LANES; k++) {
    Lane *l = &lanes[k];
    if (l->busy) continue;
    uint64_t last = l->gen == net_gen ? lane_last(l) : 0, rank = last ? last : l->m ? 1 : open < OPEN_MOST ? 2 : (uint64_t)-1;
    if (!best || rank < when) { best = l; when = rank; }
  }
  if (best) best->busy = 1;
  pthread_mutex_unlock(&lane_mx);
  if (best && best->gen != net_gen) { lane_close(best); best->gen = net_gen; }
  return best;
}
static void lane_give(Lane *l) {
  pthread_mutex_lock(&lane_mx);
  l->busy = 0;
  int start = !tidier && l->m;
  if (start) tidier = 1;
  pthread_mutex_unlock(&lane_mx);
  if (!start) return;
  // (somebody to close them when nobody has used them for a minute: there only as long as any are open)
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 64 * 1024);
  if (pthread_create(&t, &at, tidy_main, NULL) == 0) pthread_detach(t);
  else { pthread_mutex_lock(&lane_mx); tidier = 0; pthread_mutex_unlock(&lane_mx); }
  pthread_attr_destroy(&at);
}
// Connections nobody has used for a minute closed (all: every one that's idle). Returns in how many
// seconds the next is due, -1 when none is open and idle.
static int lanes_tidy(int all) {
  int next = -1;
  for (int k = 0; k < LANES; k++) {
    Lane *l = &lanes[k];
    pthread_mutex_lock(&lane_mx);
    uint64_t t = sceKernelGetProcessTimeWide(), last = l->busy ? 0 : lane_last(l);
    int due = !l->busy && l->m && (all || l->gen != net_gen || t - last >= KEEP);
    if (due) l->busy = 1;
    else if (!l->busy && l->m) { int s = (int)((KEEP - (t - last)) / 1000000) + 1; if (next < 0 || s < next) next = s; }
    pthread_mutex_unlock(&lane_mx);
    if (due) { lane_close(l); lane_give(l); }
  }
  return next;
}
static void *tidy_main(void *arg) {
  (void)arg;
  for (;;) {
    int s = lanes_tidy(0);
    if (s < 0) {
      pthread_mutex_lock(&lane_mx);
      int open = 0;
      for (int k = 0; k < LANES; k++) open |= !lanes[k].busy && lanes[k].m != NULL; // (a busy one is its thread's)
      if (!open) tidier = 0; // (whoever gives one back next starts another of these)
      pthread_mutex_unlock(&lane_mx);
      if (!open) return NULL;
      s = 1;
    }
    static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += s;
    pthread_mutex_lock(&lane_mx);
    pthread_cond_timedwait(&cv, &lane_mx, &until);
    pthread_mutex_unlock(&lane_mx);
  }
}
void lv_net_close(void) { if (up) lanes_tidy(1); }
int lv_net_idle(const char *url) {
  uint32_t host = host_of(url);
  uint64_t t = sceKernelGetProcessTimeWide();
  int n = 0;
  pthread_mutex_lock(&lane_mx);
  for (int k = 0; k < LANES; k++) {
    const Lane *l = &lanes[k];
    if (l->busy || l->gen != net_gen) continue;
    uint64_t at = lane_to(l, host);
    n += at && t - at < KEEP;
  }
  pthread_mutex_unlock(&lane_mx);
  return n;
}

struct LvHttp { int later, passing; void (*comes)(void *u, const uint8_t *b, size_t n, size_t all); void *comes_u; char referer[512], why[LV_WHY]; };
char *lv_http_why(LvHttp *h) { static char none[LV_WHY]; return h ? h->why : none; }
int lv_http_passing(const LvHttp *h) { return h && h->passing; }
void lv_http_set_referer(LvHttp *h, const char *url) { if (h) snprintf(h->referer, sizeof h->referer, "%s", url ? url : ""); }
volatile int lv_net_watching;
void lv_http_set_later(LvHttp *h, int on) { if (h) h->later = on; }
int lv_http_later(const LvHttp *h) { return h && h->later; }
void lv_http_set_comes(LvHttp *h, void (*comes)(void *u, const uint8_t *b, size_t n, size_t all), void *u) { if (h) { h->comes = comes; h->comes_u = u; } }
static volatile int no_compress;
LvHttp *lv_http_new(void) {
  lv_net_init(); // (libcurl ready before its first request: on the worker that asks)
  return calloc(1, sizeof(LvHttp));
}
void lv_http_free(LvHttp *h) { free(h); } // (its connections are the next one's)

typedef struct {
  uint8_t *b;
  FILE *f; // (to a file instead of memory)
  size_t n, cap, max;
  volatile int *cancel;
  volatile float *progress;
  int too_big;
  int64_t *total;                  // (a file that may be picked up part way: how long the whole is)
  const LvFlow *flow;              // (handed over as it comes, nothing kept here)
  CURL *curl;                      // (its request: the size it said, for the first allocation)
  int64_t from, to;                // (a part of a file: its first byte, and its last; to 0: on to the end)
  int64_t all, at;                 // (the answer to that: the whole file's size, and where it starts)
  size_t skip;                     // (a server that only sends whole files: this much of it is here already)
  int begun, full, other;          // (this answer's first bytes are in; the card is full; it isn't the rest of what's here)
  int code;                        // (curl's answer to the last try: whether it's worth picking up)
  int later;                       // (its asker's: lv_http_set_later)
  uint64_t came;                   // (all that came this time, passed over or not)
  int wait;                        // (busy: in how many seconds it said to ask again, 0: it didn't)
  const LvReq *rq;                 // (what was asked for, if it was more than an address)
  curl_off_t went;                 // (what's sent with it, as far as it's gone)
  void (*comes)(void *u, const uint8_t *b, size_t n, size_t all); // (lv_http_set_comes; whole: all of it, 0: not told)
  void *comes_u;
  size_t whole;
  int patient;         // (a place that takes its time to say anything: waited for, 40 seconds)
} Sink;

static size_t take(char *p, size_t sz, size_t nm, Sink *s) {
  size_t n = sz * nm;
  s->came += n;
  if (s->cancel && *s->cancel) return 0;
  if (!s->begun && (s->total || s->flow)) {
    s->begun = 1;
    long code = 0;
    curl_off_t len = -1;
    curl_easy_getinfo(s->curl, CURLINFO_RESPONSE_CODE, &code);
    if (curl_easy_getinfo(s->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &len) != CURLE_OK) len = -1;
    if (code != 206) { s->all = len > 0 ? (int64_t)len : 0; if (!s->flow) s->skip = (size_t)s->from; }
    else if (s->at != s->from) { s->other = 1; return 0; }
    if (code == 206 && s->all <= 0 && !s->to && len > 0) s->all = s->from + (int64_t)len;
    if (s->flow) {
      char *went = NULL;
      if (curl_easy_getinfo(s->curl, CURLINFO_EFFECTIVE_URL, &went) != CURLE_OK) went = NULL;
      if (!s->flow->begins(s->flow->u, code == 206 ? s->at : 0, s->all, code == 206, went)) return 0;
    } else { // (how long all of it is, before any of it is said to be here)
      // (picked up part way, and it isn't the length it was: another file by now, not the rest of this one)
      if (s->from > 0 && s->all > 0 && *s->total > 0 && s->all != *s->total) { s->other = 1; return 0; }
      if (s->all > 0) *s->total = s->all;
    }
  }
  if (s->flow) {
    s->n += n;
    return s->flow->comes(s->flow->u, (const uint8_t *)p, n) ? sz * nm : 0;
  }
  if (s->skip) {
    size_t k = n < s->skip ? n : s->skip;
    s->skip -= k; p += k; n -= k;
    if (!n) return sz * nm;
  }
  if (!s->n && s->curl && s->max && s->max != (size_t)-1) { // (it says how long it is: not the first megabytes of what's too long)
    curl_off_t len = -1;
    if (curl_easy_getinfo(s->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &len) == CURLE_OK && len > (curl_off_t)s->max) { s->too_big = 1; return 0; }
  }
  if (s->n + n > s->max) { s->too_big = 1; return 0; }
  if (s->f) {
    if (fwrite(p, 1, n, s->f) != n) { s->full = 1; return 0; }
    if (s->rq && s->rq->tap) s->rq->tap(s->rq->tap_u, s->n, (const uint8_t *)p, n);
    s->n += n;
    return sz * nm;
  }
  if (s->comes && !s->n) { // (told as it comes: a place for all of it first, that it stays in)
    long code = 0;
    curl_off_t len = -1;
    curl_easy_getinfo(s->curl, CURLINFO_RESPONSE_CODE, &code);
    s->whole = 0;
    if (code == 200 && curl_easy_getinfo(s->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &len) == CURLE_OK && len > 0 && (size_t)len < s->max) {
      if (s->cap <= (size_t)len) {
        uint8_t *b = realloc(s->b, (size_t)len + 1);
        if (!b) return 0;
        s->b = b; s->cap = (size_t)len + 1;
      }
      s->whole = (size_t)len;
    }
  }
  if (s->whole && s->n + n > s->whole) { s->whole = 0; s->comes(s->comes_u, NULL, 0, 0); } // (longer than it said, unpacked on the way: it may have to move)
  if (s->n + n + 1 > s->cap) {
    size_t cap = s->cap ? s->cap : 64 * 1024;
    // (the first time, room for all of it when the server said how much: one allocation, not a
    //  doubling and a copy at each)
    if (!s->cap && s->curl) {
      curl_off_t len = -1;
      if (curl_easy_getinfo(s->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &len) == CURLE_OK && len > 0 && (size_t)len < s->max) cap = (size_t)len + 1;
    }
    // (half again each time, not double, and never past the most it may be: a 33 MB file asked for
    //  64 MB, and the old block too while it was copied, on a 128 MB heap)
    while (cap < s->n + n + 1) cap += cap / 2;
    if (s->max && cap > s->max + 1) cap = s->max + 1;
    if (cap < s->n + n + 1) cap = s->n + n + 1;
    uint8_t *b = realloc(s->b, cap);
    if (!b) return 0;
    s->b = b;
    s->cap = cap;
  }
  memcpy(s->b + s->n, p, n);
  s->n += n;
  if (s->whole) s->comes(s->comes_u, s->b, s->n, s->whole);
  return sz * nm;
}
// (what comes, taken; then, where it's to come slower, a rest as long as that much should have lasted. It
//  comes 16 KB at a time at most: a cancel never waits long)
static size_t on_data(char *p, size_t sz, size_t nm, void *u) {
  Sink *s = u;
  __atomic_fetch_add(&lv_net_in, (unsigned)(sz * nm), __ATOMIC_RELAXED);
  size_t r = take(p, sz, nm, s);
  int us = s->later && lv_net_watching ? 4 : s->flow && s->flow->ease && *s->flow->ease ? 2 : 0;
  if (r && us) sceKernelDelayThread((unsigned)(r * us));
  return r;
}
// (the bytes behind each progress pointer: a transfer's size and how far, for those who show it)
static struct { volatile float *volatile p; volatile int64_t now, total; } prog_bytes[4];
void lv_http_progress_bytes(volatile float *p, int64_t *now, int64_t *total) {
  *now = *total = 0;
  for (int k = 0; k < 4; k++) if (prog_bytes[k].p == p) { *now = prog_bytes[k].now; *total = prog_bytes[k].total; return; }
}
void lv_http_progress_reset(volatile float *p) {
  if (!p) return;
  *p = 0.0f;
  for (int k = 0; k < 4; k++) if (prog_bytes[k].p == p) { prog_bytes[k].now = 0; prog_bytes[k].total = 0; prog_bytes[k].p = NULL; }
}
void lv_http_progress_say(volatile float *p, int64_t now, int64_t total) {
  if (!p) return;
  if (total > 0) *p = (float)now / (float)total;
  int k = 0;
  while (k < 4 && prog_bytes[k].p && prog_bytes[k].p != p) k++;
  if (k == 4) k = 0;
  prog_bytes[k].p = p; prog_bytes[k].now = now; prog_bytes[k].total = total;
}
static int on_progress(void *u, curl_off_t total, curl_off_t now, curl_off_t ut, curl_off_t un) {
  Sink *s = u;
  if (un != s->went) { __atomic_fetch_add(&lv_net_out, (unsigned)(un > s->went ? un - s->went : un), __ATOMIC_RELAXED); s->went = un; }
  // (a file picked up part way: all of it, whichever part this request is for; never an error page's size)
  if (s->total) { now = (curl_off_t)s->n; total = (curl_off_t)*s->total; }
  lv_http_progress_say(s->progress, now, total);
  return s->cancel && *s->cancel;
}

static int perform(LvHttp *h, const char *url, Sink *s, const char **err, const LvReq *rq);
static int busy(int st) { return st == 429 || st == 500 || st == 502 || st == 503 || st == 504; }
int lv_http_get(LvHttp *h, const char *url, uint8_t **out, size_t *n, size_t max, volatile int *cancel,
                volatile float *progress, const char **err) {
  Sink s = {NULL, NULL, 0, 0, max, cancel, progress, 0};
  if (h) { s.comes = h->comes; s.comes_u = h->comes_u; }
  *out = NULL;
  *n = 0;
  int st = perform(h, url, &s, err, NULL);
  // (a server error or "too many": once more after a second, a hiccup being the usual cause; or when it
  //  says to, if that isn't long)
  if (busy(st) && s.wait <= 5 && !(cancel && *cancel)) {
    s.n = 0;
    for (int w = 10 * (s.wait > 0 ? s.wait : 1); w > 0 && !(cancel && *cancel); w--) sceKernelDelayThread(100000);
    st = perform(h, url, &s, err, NULL);
  }
  if (st < 0) { if (s.whole) s.comes(s.comes_u, NULL, 0, 0); free(s.b); return st; }
  if (!s.b) { s.b = malloc(1); if (!s.b) return -1; s.cap = 1; }
  s.b[s.n] = 0;
  *out = s.b;
  *n = s.n;
  return st;
}

int lv_http_get_file(LvHttp *h, const char *url, const char *path, size_t *n, size_t max, volatile int *cancel,
                     volatile float *progress, const char **err) {
  char tmp[600];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  Sink s = {NULL, fopen(tmp, "wb"), 0, 0, max, cancel, progress, 0};
  *n = 0;
  if (!s.f) { if (err) *err = "No room on the memory card"; return -1; }
  char *vb = malloc(256 * 1024);
  if (vb) setvbuf(s.f, vb, _IOFBF, 256 * 1024);
  int st = perform(h, url, &s, err, NULL);
  int ok = fclose(s.f) == 0 && st == 200;
  free(vb);
  if (!ok) { remove(tmp); return st < 0 ? st : st == 200 ? -1 : st; }
  remove(path);
  if (rename(tmp, path) != 0) { remove(tmp); return -1; }
  *n = s.n;
  return st;
}

// (a download that broke part way and is worth picking up where it stopped: the connection broke,
//  stalled or couldn't be made again, or the network was gone for a moment (-1: before curl). Never
//  a cancel, a full card or "too big")
static int resumable(int code) {
  switch (code) {
    case -1: case CURLE_PARTIAL_FILE: case CURLE_RECV_ERROR: case CURLE_SEND_ERROR: case CURLE_OPERATION_TIMEDOUT:
    case CURLE_GOT_NOTHING: case CURLE_SSL_CONNECT_ERROR: case CURLE_COULDNT_CONNECT: case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_HTTP2: case CURLE_HTTP2_STREAM:
    case CURLE_SEND_FAIL_REWIND: // (a connection from before that had been closed: curl would send the file anew by itself. Whoever sends it knows best how it goes on)
      return 1;
  }
  return 0;
}

// ---- requests with a method, headers and a body (Google Drive's API) ----
// Straight into path (no .part). *n: how much of it is there already, the rest added to it, and how much
// is there after. 200: it's all there; else what went wrong, what came kept (-2: this can't be added to it).
// A connection that breaks or stalls part way is picked up where it stopped (the rest asked for with a
// Range request; a server that only sends whole files: from its start again, what's here passed over):
// up to five times without real progress, a little longer apart each time. While there's no Wi-Fi at all
// it isn't tried: waited for, two minutes.
int lv_http_req_file(LvHttp *h, const char *url, const LvReq *rq, const char *path, size_t *n, volatile int *cancel,
                     volatile float *progress, const char **err) {
  int64_t from = (int64_t)*n, total = 0;
  if (h) h->passing = 0;
  Sink s = {.f = fopen(path, from > 0 ? "r+b" : "wb"), .max = (size_t)-1, .cancel = cancel, .progress = progress, .total = &total};
  if (s.f && from > 0 && (fseeko(s.f, 0, SEEK_END) != 0 || ftello(s.f) < (off_t)from || fseeko(s.f, (off_t)from, SEEK_SET) != 0)) { fclose(s.f); s.f = NULL; }
  if (!s.f) { if (err) *err = from > 0 ? "What was there of it is gone" : "No room on the memory card"; return from > 0 ? -2 : -1; }
  // (written to the card in big pieces: the default buffer is small, and the card is slow at many small
  //  writes; they also held up everything else that read the card meanwhile)
  char *vb = malloc(256 * 1024);
  if (vb) setvbuf(s.f, vb, _IOFBF, 256 * 1024);
  s.n = (size_t)(from > 0 ? from : 0);
  int st = -1;
  for (int tries = 0, off = 0;;) {
    size_t before = s.n;
    s.from = (int64_t)s.n;
    st = perform(h, url, &s, err, rq);
    if (s.n > 0 && total > 0 && (int64_t)s.n >= total) { st = 200; break; } // (all of it; if only the goodbye failed, no matter)
    if (st == 200) break;
    if (st == 206) {
      if (total <= 0) { st = 200; break; }
      if (s.n == before) { st = -1; break; }
      continue; // (sent less than it was asked for: the rest)
    }
    // (nothing left to send of a file whose length was never said: that was all)
    if (st == 416) { st = total > 0 ? -2 : 200; break; }
    if (s.other) { st = -2; if (err) *err = "The site has another file there now"; break; }
    if (s.n == 0 || s.too_big || s.full || (cancel && *cancel) || !(st < 0 ? resumable(s.code) : busy(st))) break;
    if (s.n - before >= 64 * 1024) tries = 0;
    if (tries == 5) break;
    LOG("net: download broke (%d, %d) at %u bytes: picking it up there\n", st, s.code, (unsigned)s.n);
    for (int w = 0; w < (10 << tries) && !(cancel && *cancel); w++) sceKernelDelayThread(100000);
    for (; off < 1200 && !lv_net_online() && !(cancel && *cancel); off++) sceKernelDelayThread(100000);
    if (cancel && *cancel) { st = -1; break; }
    tries++;
  }
  if (fclose(s.f) != 0) { s.full = 1; if (st == 200) st = -1; }
  free(vb);
  if (s.full && err) *err = "No room on the memory card";
  *n = st == -2 ? 0 : s.n;
  return st;
}
int lv_http_req(LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err) {
  Sink s = {NULL, NULL, 0, 0, max, cancel, NULL, 0};
  *out = NULL;
  *n = 0;
  int st = perform(h, url, &s, err, rq);
  if (st < 0) { free(s.b); return st; }
  if (!s.b) { s.b = malloc(1); if (!s.b) return -1; s.cap = 1; }
  s.b[s.n] = 0;
  *out = s.b;
  *n = s.n;
  return st;
}

// ---- one request under way ----
typedef struct { FILE *f; const uint8_t *pre, *post; size_t npre, npost; uint64_t left, sent, at; volatile int *cancel; int later; const LvReq *rq; } Piece; // (what's to be sent: before the file's piece, the file's, after it; at: where in the file)
typedef struct {
  CURL *c;
  Lane *l;
  Sink *s;
  const LvReq *rq;
  const char *url;             // (the caller's: there until it's over)
  struct curl_slist *hl;
  Piece piece;
  size_t n0;                   // (how much of it there was before)
  int fresh, heard, again;     // (it connected anew for this; the answer's begun; it's been asked for a second time)
  int asked_out, first;        // (its host's address asked for elsewhere, `outside` below: 1 and 2 whom; what went wrong before that,)
  char first_why[160];         // (and that in words)
  int done, held;              // (held: nothing more is to come for now, lv_many_hold)
  CURLcode r;
  uint64_t begun, moved, seen; // (when it was asked for; when anything last came or went, and how much had by then)
  uint64_t idle;               // (us: how long the connection it was given hadn't been used, 0: none to there)
  char why[CURL_ERROR_SIZE];
} Ask;

static size_t on_read(char *p, size_t sz, size_t nm, void *u) {
  Piece *pc = u;
  if (pc->cancel && *pc->cancel) return CURL_READFUNC_ABORT;
  const size_t room = sz * nm;
  size_t n = room < pc->npre ? room : pc->npre;
  if (n) { memcpy(p, pc->pre, n); pc->pre += n; pc->npre -= n; }
  if (n < room && pc->left) {
    size_t k = room - n < pc->left ? room - n : (size_t)pc->left, got = fread(p + n, 1, k, pc->f);
    if (!got) return CURL_READFUNC_ABORT; // (it's shorter than it was)
    if (pc->rq && pc->rq->tap) pc->rq->tap(pc->rq->tap_u, pc->at, (const uint8_t *)p + n, got);
    pc->left -= got; pc->at += got; n += got;
  }
  if (n < room && !pc->left && pc->npost) {
    size_t k = room - n < pc->npost ? room - n : pc->npost;
    memcpy(p + n, pc->post, k); pc->post += k; pc->npost -= k; n += k;
  }
  pc->sent += n;
  if (n && pc->later && lv_net_watching) sceKernelDelayThread((unsigned)n * 4);
  return n;
}
// (from its start, the first time or again)
static int piece_begin(Piece *pc, const LvReq *rq) {
  pc->pre = rq->body; pc->npre = rq->body ? rq->body_len : 0;
  pc->post = rq->tail; pc->npost = rq->tail ? rq->tail_len : 0;
  pc->left = rq->body_n; pc->sent = 0; pc->at = rq->body_off;
  pc->rq = rq;
  return pc->f && fseeko(pc->f, (off_t)rq->body_off, SEEK_SET) == 0;
}
static size_t on_header(char *p, size_t sz, size_t nm, void *u) {
  Ask *a = u;
  Sink *s = a->s;
  size_t n = sz * nm;
  a->heard++;
  if (n > 5 && !strncasecmp(p, "HTTP/", 5)) s->all = 0; // (another answer, after a redirect)
  if (n > 14 && !strncasecmp(p, "content-range:", 14)) { // ("bytes 0-99/1234": from where, and how long all of it is)
    char v[80];
    snprintf(v, sizeof v, "%.*s", (int)(n - 14 < sizeof v - 1 ? n - 14 : sizeof v - 1), p + 14);
    const char *from = v + strcspn(v, "0123456789/"), *sl = strchr(v, '/');
    s->at = *from && *from != '/' ? strtoll(from, NULL, 10) : -1;
    s->all = sl && sl[1] >= '0' && sl[1] <= '9' ? strtoll(sl + 1, NULL, 10) : 0;
  }
  if (a->rq && a->rq->took && n > 6 && !strncasecmp(p, "range:", 6)) { // ("bytes=0-1048575": it has that much of it)
    char v[80];
    snprintf(v, sizeof v, "%.*s", (int)(n - 6 < sizeof v - 1 ? n - 6 : sizeof v - 1), p + 6);
    const char *to = strchr(v, '-');
    if (to && to[1] >= '0' && to[1] <= '9') *a->rq->took = strtoll(to + 1, NULL, 10) + 1;
  }
  if (a->rq && a->rq->location && a->rq->location_cap && n > 9 && !strncasecmp(p, "location:", 9)) {
    const char *v = p + 9;
    size_t m = n - 9;
    while (m && (*v == ' ' || *v == '\t')) { v++; m--; }
    while (m && (v[m - 1] == '\r' || v[m - 1] == '\n' || v[m - 1] == ' ')) m--;
    if (m >= a->rq->location_cap) m = a->rq->location_cap - 1;
    memcpy(a->rq->location, v, m);
    a->rq->location[m] = 0;
  }
  return n;
}
// (a new connection, before it connects: a receive window of 192 KB (128 KB if that's refused), and 128 KB (64 KB) for
//  what waits to be sent. The system's small default caps what goes over at a window per round trip, so a far-away server
//  sent slower than the Wi-Fi could take, or got less. Only ever more, and the connection goes ahead either way)
static int on_sockopt(void *u, curl_socket_t fd, curlsocktype purpose) {
  if (purpose != CURLSOCKTYPE_IPCXN) return CURL_SOCKOPT_OK;
  ((Ask *)u)->fresh = 1;
  int was = 0, want = 192 * 1024, out = 0;
  socklen_t len = sizeof was, out_len = sizeof out;
  if (getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &out, &out_len) == 0)
    for (int k = 128 * 1024; k >= 64 * 1024 && k > out && setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &k, sizeof k) != 0; k /= 2) {}
  if (getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &was, &len) == 0 && was >= want) return CURL_SOCKOPT_OK;
  if (setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &want, sizeof want) != 0) {
    want = 128 * 1024;
    if (was >= want || setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &want, sizeof want) != 0) want = was;
  }
  static volatile int said;
  if (!said) { said = 1; LOG("net: receive window %d -> %d bytes\n", was, want); }
  return CURL_SOCKOPT_OK;
}
static int ask_through(const Ask *a) { curl_off_t t = 0; return a->heard || (curl_easy_getinfo(a->c, CURLINFO_PRETRANSFER_TIME_T, &t) == CURLE_OK && t > 0); } // (connected, and its question sent)
static int ask_gets(const Ask *a) { const LvReq *rq = a->rq; return !rq || (!rq->body && !rq->body_path && (!rq->method || !strcmp(rq->method, "GET"))); } // (it sends nothing: asked for twice, it does no harm)

// What one site wants said with everything it's asked: its host, and the token it gave out (Redgifs')
static struct { char host[64], say[1100]; } bearer;
static pthread_mutex_t bearer_mx = PTHREAD_MUTEX_INITIALIZER;
void lv_http_set_bearer(const char *host, const char *token) {
  pthread_mutex_lock(&bearer_mx);
  snprintf(bearer.host, sizeof bearer.host, "%s", host ? host : "");
  if (token && token[0] && strlen(token) < sizeof bearer.say - 32) snprintf(bearer.say, sizeof bearer.say, "Authorization: Bearer %s", token); else bearer.host[0] = bearer.say[0] = 0;
  pthread_mutex_unlock(&bearer_mx);
}
static int bearer_to(const char *url, char *out, size_t cap) {
  int is = 0;
  if (strncmp(url, "https://", 8)) return 0;
  pthread_mutex_lock(&bearer_mx);
  const size_t l = strlen(bearer.host);
  if (l && !strncmp(url + 8, bearer.host, l) && url[8 + l] == '/') is = snprintf(out, cap, "%s", bearer.say) < (int)cap;
  pthread_mutex_unlock(&bearer_mx);
  return is;
}

// A host whose address the network's own name server doesn't give: it's slow with sites few people ask for (the Vita asks it
// once and that's that), or it won't say, or says somewhere else, as some providers do with sites like these (then a certificate
// that isn't the site's comes back). Its address is asked for once more over https, from Cloudflare or else Google, as browsers
// do; which hosts needed that is kept, and so is for which it was no help, for five minutes. The site's certificate is
// checked as ever
static const char *outside[2] = {"https://1.1.1.1/dns-query", "https://8.8.8.8/dns-query"};
enum { OUT_HOSTS = 24 };
static struct { uint32_t host; int by; uint64_t at; } out_to[OUT_HOSTS]; // (by: whom to ask, 1 or 2; -1: no use asking)
static pthread_mutex_t out_mx = PTHREAD_MUTEX_INITIALIZER;
static int out_by(const char *url) {
  const uint32_t host = host_of(url);
  int by = 0;
  pthread_mutex_lock(&out_mx);
  for (int k = 0; k < OUT_HOSTS; k++) if (out_to[k].host == host && (out_to[k].by > 0 || sceKernelGetProcessTimeWide() - out_to[k].at < 300000000ull)) by = out_to[k].by;
  pthread_mutex_unlock(&out_mx);
  return by;
}
static void out_note(const char *url, int by) {
  const uint32_t host = host_of(url);
  int at = 0;
  pthread_mutex_lock(&out_mx);
  for (int k = 0; k < OUT_HOSTS; k++) { if (out_to[k].host == host) { at = k; break; } if (out_to[k].at < out_to[at].at) at = k; }
  out_to[at].host = host; out_to[at].by = by; out_to[at].at = sceKernelGetProcessTimeWide();
  pthread_mutex_unlock(&out_mx);
}

// Asked for: what it's to be like, and on its way with whatever else is on that lane (its handle k). 0, or
// -1: it couldn't be (a->why). Either way ask_end is next, once it's done.
static int ask_begin(Ask *a, Lane *l, int k, const LvHttp *h, const char *url, Sink *s, const LvReq *rq) {
  memset(a, 0, sizeof *a);
  a->l = l; a->s = s; a->rq = s->rq = rq; a->url = url; a->n0 = s->n;
  if (rq && rq->took) *rq->took = 0;
  a->r = CURLE_FAILED_INIT; a->done = 1;
  s->code = -1; // (until curl has tried)
  s->later = h && h->later;
  s->begun = 0; s->all = 0; s->at = -1; s->skip = 0; s->came = 0;
  CURL *c = a->c = s->curl = l ? lane_handle(l, k) : NULL;
  if (!c) { snprintf(a->why, sizeof a->why, "No network"); return -1; }
  curl_easy_reset(c); // (the connections themselves stay open)
  curl_easy_setopt(c, CURLOPT_PRIVATE, a);
  // (a search that's sent, not asked for by its address: the JSON comes with it, "...#lv-json:{...}". Only what's before that is the address)
  // (or as much of a file as its beginning: "...#lv-part:131072". Enough of a GIF for its first picture)
  // (or a form's fields: "...#lv-form:a=b&c=d")
  const char *const json = strstr(url, "#lv-json:"), *const with = json ? json : strstr(url, "#lv-form:"), *const part = with ? NULL : strstr(url, "#lv-part:");
  if (part) {
    char at[1200], much[48];
    const char *from = strchr(part, '@'); // ("#lv-part:160@320": 160 bytes from the 320th on)
    const long long skip = from ? atoll(from + 1) : 0;
    snprintf(at, sizeof at, "%.*s", (int)(part - url), url);
    snprintf(much, sizeof much, "%lld-%lld", skip, skip + atol(part + 9) - 1);
    curl_easy_setopt(c, CURLOPT_URL, at);
    if (!s->total && !s->flow && !s->from) curl_easy_setopt(c, CURLOPT_RANGE, much);
  } else if (with) {
    char at[600];
    snprintf(at, sizeof at, "%.*s", (int)(with - url), url);
    curl_easy_setopt(c, CURLOPT_URL, at);
    if (!rq) {
      curl_easy_setopt(c, CURLOPT_COPYPOSTFIELDS, with + 9);
      if (json) a->hl = curl_slist_append(a->hl, "Content-Type: application/json"); // (a form is what curl says it is by itself)
    }
  } else curl_easy_setopt(c, CURLOPT_URL, url);
  if (!rq) { char say[sizeof bearer.say]; if (bearer_to(url, say, sizeof say)) a->hl = curl_slist_append(a->hl, say); }
  if (!rq && a->hl) curl_easy_setopt(c, CURLOPT_HTTPHEADER, a->hl);
  curl_easy_setopt(c, CURLOPT_USERAGENT, UA);
  curl_easy_setopt(c, CURLOPT_COOKIEFILE, ""); // (cookies kept, in memory: a video page's for its file)
  // (ThatPervert's pictures, too, are only handed over to who says that's where they come from; Gelbooru's, Pixiv's and TOONTOP's as well)
  if (!(h && h->referer[0])) {
    static const char *const FROM[][2] = {{".thatpervert.com/", "https://thatpervert.com/"}, {"//img", "https://gelbooru.com/"}, {"//i.pximg.net/", "https://www.pixiv.net/"}, {"//www.pixiv.net/", "https://www.pixiv.net/"},
                                         {".toontop.io/", "https://toontop.io/"}, {".ttfiles.site/", "https://toontop.io/"}};
    for (int k = 0; k < 6; k++) if (strstr(url, FROM[k][0]) && (k != 1 || strstr(url, ".gelbooru.com/"))) { curl_easy_setopt(c, CURLOPT_REFERER, FROM[k][1]); break; }
  }
  if (h && h->referer[0]) curl_easy_setopt(c, CURLOPT_REFERER, h->referer); // (a video's file: the page it's on, as a browser says; some sites send a stub without it)
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https,http");
  // (the JSON comes compressed: a fraction of its size; if unpacking ever fails, everything after
  // comes plain, as Vita3K's zlib needs. Not a video played as it comes: it's compressed already, the
  // player needs the file's own bytes and sizes, and a download picked up part way asks for a range
  // of those)
  if (!no_compress && !part && !s->total && !s->flow) curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "gzip"); // (nor a part: of the bytes as they are)
  if (s->flow || s->from > 0) { // (a part of a file; take() sees to what comes. A flow's first too, as browsers ask for a video: it says whether the site sends parts)
    char part[64];
    int n = snprintf(part, sizeof part, "%lld-", (long long)s->from);
    if (s->to > 0) snprintf(part + n, sizeof part - n, "%lld", (long long)s->to);
    curl_easy_setopt(c, CURLOPT_RANGE, part);
  }
  // (a file's bytes only, never an error page's written among them)
  if (s->total || s->flow) curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
  // (TLS: ChaCha20-Poly1305 asked for first, then AES-128-GCM, then OpenSSL's usual list. VitaSDK's
  //  OpenSSL (1.1.1) is built without assembly, so the Vita's CPU decrypts every byte of a video in
  //  plain C while it plays it: ChaCha20-Poly1305 is a few adds, XORs and rotates per byte, around a
  //  third of what AES-GCM's table lookups cost there. The big sites and CDNs follow a client that puts
  //  it first; servers that choose for themselves still do. 1.2 and 1.3 have separate lists)
#if !defined(OPENSSL_NO_CHACHA) && !defined(OPENSSL_NO_POLY1305)
  curl_easy_setopt(c, CURLOPT_SSL_CIPHER_LIST, "ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:"
                   "ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256:ALL:!COMPLEMENTOFDEFAULT:!eNULL");
  curl_easy_setopt(c, CURLOPT_TLS13_CIPHERS, "TLS_CHACHA20_POLY1305_SHA256:TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384");
#endif
  if (ca_load() == 0) {
    curl_easy_setopt(c, CURLOPT_CAINFO, NULL);
    curl_easy_setopt(c, CURLOPT_CAPATH, NULL);
    curl_easy_setopt(c, CURLOPT_SSL_CTX_FUNCTION, ca_into_ctx);
  } else curl_easy_setopt(c, CURLOPT_CAINFO, cafile); // (none could be read: OpenSSL tries, and says why)
  curl_easy_setopt(c, CURLOPT_CA_CACHE_TIMEOUT, 0L); // (the store is filled by ca_into_ctx: nothing of curl's to keep)
  curl_easy_setopt(c, CURLOPT_DNS_CACHE_TIMEOUT, 900L); // (a name's address, good for a quarter of an hour; looked up again if there's no getting through to it)
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
  // (what has all but stopped: ask_watch sees sooner to what has stopped altogether)
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, s->total || s->flow ? 1024L : 200L);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, s->total || s->flow ? 10L : s->patient ? 40L : 20L);
  // (a page (an answer to read, not a file being downloaded with its progress shown): 45 seconds at
  //  most in all. A server trickling bytes held a thread for minutes: "stuck loading")
  if (!s->f && !s->progress && !s->flow && s->max && s->max <= (8u << 20)) curl_easy_setopt(c, CURLOPT_TIMEOUT, 45L);
  // (a big file: bigger reads from the socket, fewer passes through the write callback)
  curl_easy_setopt(c, CURLOPT_BUFFERSIZE, s->total || s->flow ? 256L * 1024 : 64L * 1024);
  curl_easy_setopt(c, CURLOPT_SOCKOPTFUNCTION, on_sockopt);
  curl_easy_setopt(c, CURLOPT_SOCKOPTDATA, a);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, s);
  curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
  curl_easy_setopt(c, CURLOPT_HEADERDATA, a);
  if (s->progress || (rq && (rq->body || rq->body_path))) { // (and to count what's sent)
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, s);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  }
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, a->why);
  if (proxy[0]) { curl_easy_setopt(c, CURLOPT_PROXY, proxy); curl_easy_setopt(c, CURLOPT_NOPROXY, "127.0.0.1,localhost"); }
  if (rq) {
    for (const char *const *x = rq->headers; x && *x; x++) a->hl = curl_slist_append(a->hl, *x);
    a->hl = curl_slist_append(a->hl, "Expect:"); // (no waiting for "100 Continue")
    if (rq->body_path) {
      a->piece = (Piece){.f = fopen(rq->body_path, "rb"), .cancel = s->cancel, .later = s->later};
      if (a->piece.f) setvbuf(a->piece.f, NULL, _IONBF, 0); // (curl takes 64 KB at a time: straight from the card, not 1 KB at a time)
      if (!piece_begin(&a->piece, rq)) { snprintf(a->why, sizeof a->why, "The file couldn't be read"); return -1; }
      curl_easy_setopt(c, CURLOPT_UPLOAD, 1L);
      curl_easy_setopt(c, CURLOPT_READFUNCTION, on_read);
      curl_easy_setopt(c, CURLOPT_READDATA, &a->piece);
      curl_easy_setopt(c, CURLOPT_INFILESIZE_LARGE, (curl_off_t)(a->piece.npre + a->piece.left + a->piece.npost));
      if (rq->method) curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, rq->method);
    } else if (rq->body) {
      curl_easy_setopt(c, CURLOPT_POSTFIELDS, rq->body);
      curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)rq->body_len);
      if (rq->method && strcmp(rq->method, "POST")) curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, rq->method);
    } else if (rq->method) {
      curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, rq->method);
      if (!strcmp(rq->method, "PUT")) { curl_easy_setopt(c, CURLOPT_UPLOAD, 1L); curl_easy_setopt(c, CURLOPT_INFILESIZE_LARGE, (curl_off_t)0); }
      if (!strcmp(rq->method, "HEAD")) curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
    }
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, a->hl);
    if (rq->location && rq->location_cap) { rq->location[0] = 0; curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L); }
  }
  const int by = proxy[0] ? 0 : out_by(url);
  if (by > 0) { curl_easy_setopt(c, CURLOPT_DOH_URL, outside[by - 1]); a->asked_out = by; }
  a->begun = a->moved = sceKernelGetProcessTimeWide();
  uint64_t used = lane_to(l, host_of(url));
  a->idle = used ? a->begun - used + 1 : 0;
  if (curl_multi_add_handle(l->m, c) != CURLM_OK) { snprintf(a->why, sizeof a->why, "No network"); return -1; }
  a->done = 0;
  return 0;
}
static void ask_stop(Ask *a, CURLcode r) { curl_multi_remove_handle(a->l->m, a->c); a->r = r; a->done = 1; } // (its connection goes with it)
// (looked at each time round. What curl waits for by itself takes it 20 seconds to give up on)
static void ask_watch(Ask *a) {
  Sink *s = a->s;
  if (a->done) return;
  if (s->cancel && *s->cancel) { ask_stop(a, CURLE_ABORTED_BY_CALLBACK); return; }
  uint64_t t = sceKernelGetProcessTimeWide(), seen = s->came + a->piece.sent + (uint64_t)a->heard;
  if (seen != a->seen || a->held) { a->seen = seen; a->moved = t; return; }
  uint64_t still = t - a->moved;
  if (still < 2000000) return;
  if (!lv_net_online()) { snprintf(a->why, sizeof a->why, "The Wi-Fi was lost"); ask_stop(a, CURLE_COULDNT_CONNECT); return; }
  // (a connection from before that says nothing: most likely it's been gone for a while, and nobody told
  //  us. Asked for again on a new one, which is there in half a second)
  if (!s->patient && !a->fresh && !a->heard && !a->again && ask_gets(a) && still > (a->idle > 1000000 ? 4000000 : 10000000)) { LOG("net: no word on an old connection: a new one\n"); lv_net_reset(); a->l->gen = net_gen; ask_stop(a, CURLE_GOT_NOTHING); return; }
  // (a big file that came and stopped: a new connection is quicker than waiting for that one to come
  //  round. Whoever asked goes on from where it was)
  if ((s->total || s->flow) && still > (a->heard ? 4000000 : 10000000)) { ask_stop(a, CURLE_OPERATION_TIMEDOUT); return; }
  if (!s->total && !s->flow && !s->f && a->heard && !a->again && ask_gets(a) && still > 8000000) { s->n = a->n0; ask_stop(a, CURLE_GOT_NOTHING); }
}
// (it has ended: 1 for good, 0: asked for once more. A connection that broke before anything came, an old
//  one the server had closed or one that died in a sleep: once more on a new one, never the same. Only
//  requests that send nothing, and only when nothing was kept yet)
static int ask_over(Ask *a) {
  Sink *s = a->s;
  CURLcode r = a->r;
  int plain = 0;
  // (no such host, or somebody else there: its address from elsewhere)
  const int lost = r == CURLE_COULDNT_RESOLVE_HOST, wrong = r == CURLE_PEER_FAILED_VERIFICATION || r == CURLE_COULDNT_CONNECT || r == CURLE_SSL_CONNECT_ERROR;
  if ((lost || (wrong && !a->asked_out && (r == CURLE_PEER_FAILED_VERIFICATION || a->again))) && a->asked_out < 2 && !proxy[0] && !s->came && s->n == a->n0 && !(s->cancel && *s->cancel) && lv_net_online() &&
      (a->asked_out || out_by(a->url) >= 0)) {
    LOG("net: %.*s: %s; its address asked for from %s\n", (int)strcspn(a->url, "?"), a->url, a->why[0] ? a->why : curl_easy_strerror(r), outside[a->asked_out]);
    if (!a->asked_out) { a->first = (int)r; snprintf(a->first_why, sizeof a->first_why, "%s", a->why); }
    curl_easy_setopt(a->c, CURLOPT_DOH_URL, outside[a->asked_out++]);
    curl_easy_setopt(a->c, CURLOPT_DNS_CACHE_TIMEOUT, 0L);
  } else if (r == CURLE_BAD_CONTENT_ENCODING && !no_compress) { no_compress = plain = 1; s->n = a->n0; if (s->f) fseeko(s->f, (off_t)s->n, SEEK_SET); }
  else if (a->again || !ask_gets(a) || s->n != a->n0 || (s->cancel && *s->cancel) || !lv_net_online() ||
           !(r == CURLE_RECV_ERROR || r == CURLE_SEND_ERROR || r == CURLE_GOT_NOTHING || r == CURLE_SSL_CONNECT_ERROR || r == CURLE_PARTIAL_FILE || r == CURLE_COULDNT_CONNECT)) return 1;
  s->begun = 0; s->all = 0; s->at = -1; s->skip = 0; s->came = 0;
  if (plain) curl_easy_setopt(a->c, CURLOPT_ACCEPT_ENCODING, NULL);
  if (a->piece.f) piece_begin(&a->piece, a->rq);
  curl_easy_setopt(a->c, CURLOPT_FRESH_CONNECT, 1L);
  if (r == CURLE_COULDNT_CONNECT) curl_easy_setopt(a->c, CURLOPT_DNS_CACHE_TIMEOUT, 0L); // (it may have moved)
  a->why[0] = 0;
  a->again = 1; a->fresh = a->heard = 0; a->seen = 0;
  a->begun = a->moved = sceKernelGetProcessTimeWide();
  if (curl_multi_add_handle(a->l->m, a->c) != CURLM_OK) return 1;
  a->done = 0;
  return 0;
}
// (over for good: the site's answer, or -1 and why)
static int ask_end(Ask *a) {
  Sink *s = a->s;
  CURL *c = a->c;
  CURLcode r = a->r;
  long status = 0;
  s->code = c && r != CURLE_FAILED_INIT ? (int)r : -1;
  if (c) curl_easy_setopt(c, CURLOPT_ERRORBUFFER, NULL); // (a's own: curl keeps its handle, and may say something as it closes)
  if (a->piece.f) fclose(a->piece.f);
  a->piece.f = NULL;
  curl_slist_free_all(a->hl);
  a->hl = NULL;
  if (!c || r == CURLE_FAILED_INIT) return -1;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  curl_off_t wait = 0;
  if (busy((int)status) && curl_easy_getinfo(c, CURLINFO_RETRY_AFTER, &wait) == CURLE_OK) s->wait = (int)(wait > 3600 ? 3600 : wait);
  if (r == CURLE_HTTP_RETURNED_ERROR && status >= 400) r = CURLE_OK; // (the site's answer, said below)
  if (a->asked_out && !(s->cancel && *s->cancel)) { // (its address asked for elsewhere: was that any use?)
    if (r == CURLE_OK) out_note(a->url, a->asked_out);
    else if (lv_net_online() && (a->first || r == CURLE_COULDNT_RESOLVE_HOST)) out_note(a->url, a->first ? -1 : 0);
    if (r == CURLE_COULDNT_RESOLVE_HOST && a->first && a->first != (int)r) { r = (CURLcode)a->first; snprintf(a->why, sizeof a->why, "%s", a->first_why); }
  }
  if (r == CURLE_OK) {
    char *went = NULL;
    lane_note(a->l, a->url);
    if (curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &went) == CURLE_OK && went && host_of(went) != host_of(a->url)) lane_note(a->l, went);
    if (status >= 400) snprintf(a->why, sizeof a->why, "The site answered %ld", status);
    if (status == 206 && !s->total && !s->flow && strstr(a->url, "#lv-part:")) return 200; // (that part is all that was wanted)
    return (int)status;
  }
  if (s->too_big) snprintf(a->why, sizeof a->why, "Too big for the Vita");
  else if (s->cancel && *s->cancel) snprintf(a->why, sizeof a->why, "Cancelled");
  else if (!a->why[0]) snprintf(a->why, sizeof a->why, "%s", curl_easy_strerror(r));
  { // (which address failed, and why: in the log, for the reports; the address cut at its path)
    char host[120];
    const char *hp = strstr(a->url, "://");
    snprintf(host, sizeof host, "%s", hp ? hp + 3 : a->url);
    host[strcspn(host, "/?")] = 0;
    LOG("net fail %s: %d %s\n", host, (int)r, a->why);
  }
  if (r == CURLE_COULDNT_RESOLVE_HOST) { // (curl's words are for who knows what resolving is)
    char host[120];
    const char *hp = strstr(a->url, "://");
    snprintf(host, sizeof host, "%s", hp ? hp + 3 : a->url);
    host[strcspn(host, "/?:")] = 0;
    snprintf(a->why, sizeof a->why, "%s can't be found: it's gone, or this network blocks it", host);
  }
  // (a certificate "not yet valid" or "expired" everywhere is usually the Vita's own clock: it's
  //  said so, and the check stays on)
  if ((r == CURLE_PEER_FAILED_VERIFICATION || r == CURLE_SSL_CACERT_BADFILE || r == CURLE_SSL_CERTPROBLEM) &&
      (strcasestr(a->why, "not yet valid") || strcasestr(a->why, "expired") || time(NULL) < 1735689600 /* 2025-01-01 */))
    snprintf(a->why, sizeof a->why, "The Vita's date or time looks wrong: set it in the Vita's Settings (secure sites check it)");
  return -1;
}
// (all there is to do on a lane now; nothing, and it waits up to ms for something. Never long: what's
//  asked for may not be wanted any more, and nothing here can be woken for that)
static void lane_run(Lane *l, int ms) {
  int on = 0, n = 0, over = 0;
  curl_multi_perform(l->m, &on);
  for (CURLMsg *m; (m = curl_multi_info_read(l->m, &n));) {
    Ask *a = NULL;
    if (m->msg != CURLMSG_DONE) continue;
    CURL *c = m->easy_handle;
    CURLcode r = m->data.result; // (m is gone with the handle)
    if (curl_easy_getinfo(c, CURLINFO_PRIVATE, &a) != CURLE_OK || !a) continue;
    ask_stop(a, r);
    over++;
  }
  if (!over && on && ms > 0) curl_multi_poll(l->m, NULL, 0, ms, NULL);
}

// (what went wrong, in words: each thread's own, until its next request. Not a __thread: the Vita's
//  compiler makes that by itself, and one for all threads together when pthread_cancel isn't linked in)
static pthread_key_t why_key;
static pthread_once_t why_once = PTHREAD_ONCE_INIT;
static void why_begin(void) { pthread_key_create(&why_key, free); }
static char *why_mine(void) {
  static char last[CURL_ERROR_SIZE]; // (out of memory: better this than nothing)
  pthread_once(&why_once, why_begin);
  char *w = pthread_getspecific(why_key);
  if (!w && (w = calloc(1, CURL_ERROR_SIZE)) && pthread_setspecific(why_key, w) != 0) { free(w); w = NULL; }
  return w ? w : last;
}
void (*volatile lv_net_tell)(const char *what, const char *of);
#define TELL(what, of) do { void (*const tell_)(const char *, const char *) = lv_net_tell; if (tell_) tell_(what, of); } while (0)
static int perform(LvHttp *h, const char *url, Sink *s, const char **err, const LvReq *rq) {
  char *const why = why_mine();
  s->code = -1; // (until curl has tried: no network, offline)
  why[0] = 0;
  if (err) *err = why;
  if (h) h->passing = 1;
  if (!url || !url[0]) { if (h) h->passing = 0; snprintf(why, CURL_ERROR_SIZE, "No address to fetch"); return -1; }
  // (the first request: libcurl and OpenSSL started here, on this worker)
  if (lv_net_init() < 0 || !h) { snprintf(why, CURL_ERROR_SIZE, "No network"); return -1; }
  // (no Wi-Fi: said at once, rather than each request waiting out its connect timeout)
  if (!lv_net_online()) { snprintf(why, CURL_ERROR_SIZE, "Offline: turn on Wi-Fi in the Vita's settings"); return -1; }
  TELL("asks", url);
  Lane *l = lane_take(url);
  Ask a;
  if (ask_begin(&a, l, 0, h, url, s, rq) == 0)
    do { while (!a.done) { lane_run(l, 80); ask_watch(&a); } } while (!ask_over(&a));
  int st = ask_end(&a);
  if (l) lane_give(l);
  snprintf(why, CURL_ERROR_SIZE, "%s", a.why);
  h->passing = busy(st) || (st < 0 && !s->too_big && resumable(s->code));
  TELL("reads the answer of", url);
  return st;
}

// ---- several at once, on one thread ----
struct LvMany {
  int most, run;
  int apart;    // (each goes to a site of its own)
  uint64_t few; // (the site said it's too many: one at a time until then)
  Lane *l;
  LvHttp h;
  struct { int on, st; void *tag; char *url, *ref, *path, *vb; const LvReq *rq; Ask a; Sink s; uint64_t due; } q[AT_ONCE]; // (on: 1 under way, 2 to be asked for again when it's due)
};
LvMany *lv_many_new(int most) {
  lv_net_init();
  LvMany *m = calloc(1, sizeof *m);
  if (m) m->most = most < 1 ? 1 : most > AT_ONCE ? AT_ONCE : most;
  return m;
}
void lv_many_set_later(LvMany *m, int on) { if (m) m->h.later = on; }
void lv_many_set_apart(LvMany *m, int on) { if (m) m->apart = on; }
int lv_many_running(const LvMany *m) { return m ? m->run : 0; }
int lv_many_room(const LvMany *m) {
  if (!m) return 0;
  int most = !m->apart && m->few > sceKernelGetProcessTimeWide() ? 1 : m->most;
  // (the first one to a place it isn't connected to goes ahead by itself until it's through: the others
  //  say a short hello then, and meanwhile the Vita has one to work out, not three)
  // (but no longer than 1.2 seconds: a site that's slow to answer the door doesn't hold up what's for others)
  int going = !m->run || m->apart;
  const uint64_t late = sceKernelGetProcessTimeWide() - 1200000;
  for (int k = 0; k < AT_ONCE; k++) if (m->q[k].on) going |= m->q[k].on != 1 || m->q[k].a.done || (m->q[k].a.idle && !m->q[k].a.fresh) || m->q[k].a.begun < late || ask_through(&m->q[k].a);
  if (!going) return 0;
  return most > m->run ? most - m->run : 0;
}
static void many_ask(LvMany *m, int k) {
  if (!m->l) m->l = lane_take(m->q[k].url);
  snprintf(m->h.referer, sizeof m->h.referer, "%s", m->q[k].ref ? m->q[k].ref : "");
  m->q[k].on = 1;
  Ask *a = &m->q[k].a;
  Sink *s = &m->q[k].s;
  const char *no = NULL;
  if (m->q[k].path) {
    if (!s->f && (s->f = fopen(m->q[k].path, "wb"))) { if ((m->q[k].vb = malloc(64 * 1024))) setvbuf(s->f, m->q[k].vb, _IOFBF, 64 * 1024); }
    else if (s->f) rewind(s->f);
    if (!s->f) no = "No room on the memory card";
  }
  if (!no && !lv_net_online()) no = "Offline: turn on Wi-Fi in the Vita's settings";
  if (!no) { ask_begin(a, m->l, k, &m->h, m->q[k].url, s, m->q[k].rq); return; }
  memset(a, 0, sizeof *a);
  a->done = 1; a->r = CURLE_FAILED_INIT; a->s = s;
  snprintf(a->why, sizeof a->why, "%s", no);
}
static int many_put(LvMany *m, const char *url, const char *referer, const LvReq *rq, const char *path, const Sink *how, void *tag) {
  if (!m || !url || !url[0]) return 0;
  for (int k = 0; k < AT_ONCE; k++) {
    if (m->q[k].on) continue;
    memset(&m->q[k], 0, sizeof m->q[k]);
    if (!(m->q[k].url = strdup(url))) return 0;
    m->q[k].tag = tag;
    m->q[k].rq = rq;
    m->q[k].ref = referer && referer[0] ? strdup(referer) : NULL;
    m->q[k].path = path ? strdup(path) : NULL;
    m->q[k].s = *how;
    m->run++;
    many_ask(m, k);
    return 1;
  }
  return 0;
}
size_t lv_many_had(const LvMany *m, const void *tag) { for (int k = 0; m && k < AT_ONCE; k++) if (m->q[k].on && m->q[k].tag == tag) return m->q[k].s.n; return 0; }
int lv_many_req(LvMany *m, const char *url, const char *referer, const LvReq *rq, const char *path, size_t max, volatile int *cancel, void *tag) { return many_put(m, url, referer, rq, path, &(Sink){.max = max, .cancel = cancel}, tag); }
int lv_many_wait(LvMany *m, const char *url, const LvReq *rq, size_t max, volatile int *cancel, void *tag) { return many_put(m, url, NULL, rq, NULL, &(Sink){.max = max, .cancel = cancel, .patient = 1}, tag); }
int lv_many_add(LvMany *m, const char *url, const char *referer, size_t max, volatile int *cancel, void *tag) { return lv_many_req(m, url, referer, NULL, NULL, max, cancel, tag); }
int lv_many_flow(LvMany *m, const char *url, const char *referer, int64_t from, int64_t to, const LvFlow *f, volatile int *cancel, void *tag) {
  return many_put(m, url, referer, NULL, NULL, &(Sink){.flow = f, .cancel = cancel, .from = from, .to = to > from ? to - 1 : 0}, tag);
}
// (one over: the next free)
static void many_out(LvMany *m, int k, LvGot *g) {
  Sink *s = &m->q[k].s;
  g->tag = m->q[k].tag;
  g->st = m->q[k].st;
  g->b = NULL; g->n = 0;
  g->again = busy(g->st) || (g->st < 0 && !s->other && resumable(s->code));
  g->other = s->other;
  g->big = s->too_big;
  g->wait = s->wait;
  snprintf(g->err, sizeof g->err, "%s", m->q[k].a.why);
  if (s->f) {
    if (fclose(s->f) != 0 && g->st >= 200 && g->st < 300) g->st = -1;
    g->n = s->n;
    if (g->st < 200 || g->st >= 300) { // (not the file: what the site says of that)
      FILE *f = g->st >= 0 ? fopen(m->q[k].path, "rb") : NULL;
      if ((g->b = f ? calloc(1, 4097) : NULL)) g->n = fread(g->b, 1, 4096, f);
      if (f) fclose(f);
      remove(m->q[k].path);
    }
  } else if (g->st >= 0 && !s->flow) {
    if (!s->b) { s->b = malloc(1); s->cap = 1; }
    if (s->b) { s->b[s->n] = 0; g->b = s->b; g->n = s->n; s->b = NULL; } else g->st = -1;
  }
  free(s->b);
  free(m->q[k].url); free(m->q[k].ref); free(m->q[k].path); free(m->q[k].vb);
  memset(&m->q[k], 0, sizeof m->q[k]);
  if (--m->run == 0 && m->l) { lane_give(m->l); m->l = NULL; }
}
int lv_many_next(LvMany *m, int ms, LvGot *g) {
  if (!m || !m->run) return 0;
  uint64_t until = sceKernelGetProcessTimeWide() + (uint64_t)ms * 1000;
  int room = lv_many_room(m);
  for (;;) {
    uint64_t t = sceKernelGetProcessTimeWide();
    int under = 0;
    for (int k = 0; k < AT_ONCE; k++) {
      if (m->q[k].on == 1) {
        Ask *a = &m->q[k].a;
        ask_watch(a);
        if (!a->done || (a->c && a->r != CURLE_FAILED_INIT && !ask_over(a))) { under++; continue; }
        int st = m->q[k].st = ask_end(a), off = a->s->cancel && *a->s->cancel;
        // (busy, or too many at once: once more in a while, as lv_http_get, and one at a time for now)
        if (st == 429) m->few = t + 30000000;
        if (busy(st) && !off && !a->s->flow && !m->q[k].due && a->s->wait <= 5) { m->q[k].on = 2; m->q[k].due = t + (uint64_t)(a->s->wait > 0 ? a->s->wait : 1) * 1000000; a->s->n = 0; continue; }
        many_out(m, k, g);
        return 1;
      }
      if (m->q[k].on == 2) {
        volatile int *no = m->q[k].s.cancel;
        if (no && *no) { m->q[k].st = -1; snprintf(m->q[k].a.why, sizeof m->q[k].a.why, "Cancelled"); many_out(m, k, g); return 1; }
        if (t >= m->q[k].due) { many_ask(m, k); under++; }
      }
    }
    if (t >= until || (!room && lv_many_room(m))) return 0; // (there's room now: the next one's asked for)
    int left = (int)((until - t) / 1000) + 1;
    if (left > 80) left = 80;
    if (under) lane_run(m->l, left); else sceKernelDelayThread((unsigned)left * 1000);
  }
}
static void many_drop(LvMany *m, int k) {
  if (m->q[k].on == 1 && !m->q[k].a.done) ask_stop(&m->q[k].a, CURLE_ABORTED_BY_CALLBACK);
  if (m->q[k].on == 1) ask_end(&m->q[k].a);
  LvGot g;
  m->q[k].st = -1;
  many_out(m, k, &g);
}
void lv_many_stop(LvMany *m, const void *tag) { for (int k = 0; m && k < AT_ONCE; k++) if (m->q[k].on && m->q[k].tag == tag) many_drop(m, k); }
void lv_many_hold(LvMany *m, const void *tag, int on) {
  for (int k = 0; m && k < AT_ONCE; k++) {
    Ask *a = &m->q[k].a;
    if (m->q[k].on != 1 || m->q[k].tag != tag || a->held == on || a->done) continue;
    a->held = on;
    curl_easy_pause(a->c, on ? CURLPAUSE_RECV : CURLPAUSE_CONT); // (let go on, some of it may be handed over here and now)
  }
}
void lv_many_free(LvMany *m) {
  if (!m) return;
  for (int k = 0; k < AT_ONCE; k++) if (m->q[k].on) many_drop(m, k);
  free(m);
}
