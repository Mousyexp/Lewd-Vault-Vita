#include "near.h"
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { PIECE = 4 * 1024 * 1024, CHUNK = 64 * 1024, QUIET = 20 }; // (a file goes in pieces this long; QUIET: seconds with nothing moving are the end of a connection)

int lv_near_blocking(int s, int on) {
#ifdef __vita__
#ifndef SO_NONBLOCK
#define SO_NONBLOCK 0x1100 // (SCE_NET_SO_NBIO)
#endif
  int no = !on;
  return setsockopt(s, SOL_SOCKET, SO_NONBLOCK, &no, sizeof no) == 0;
#else
  const int f = fcntl(s, F_GETFL, 0);
  return fcntl(s, F_SETFL, on ? f & ~O_NONBLOCK : f | O_NONBLOCK) == 0;
#endif
}
int lv_near_ready(int s, int writing, int ms, volatile int *stop) {
  for (int left = ms;; left -= 100) { // (ms 0: just looked at)
    fd_set f;
    FD_ZERO(&f);
    FD_SET(s, &f);
    struct timeval tv = {0, (left < 100 ? left : 100) * 1000};
    const int r = select(s + 1, writing ? NULL : &f, writing ? &f : NULL, NULL, &tv);
    if (r) return r > 0;
    if (left <= 100 || (stop && *stop)) return 0;
  }
}
int lv_near_connected(int s, int ms, volatile int *stop) {
  int e = 0;
  socklen_t l = sizeof e;
  return lv_near_ready(s, 1, ms, stop) && getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &l) == 0 && e == 0 && lv_near_blocking(s, 1);
}

void lv_near_close(LvNear *n) {
  if (n->kept) close(n->s);
  n->kept = 0; n->s = -1;
}
static int stopped(const LvNear *n) { return n->stop && *n->stop; }
static int put(LvNear *n, const void *b, size_t len) {
  for (const char *p = b; len;) {
    if (!lv_near_ready(n->s, 1, QUIET * 1000, n->stop)) return 0;
    const long k = (long)send(n->s, p, len > CHUNK ? CHUNK : len, MSG_NOSIGNAL);
    if (k <= 0) return 0;
    p += k; len -= (size_t)k;
  }
  return 1;
}
typedef struct { const void *mem; const LvNearFile *f; uint64_t at; long long len; } Body; // (what goes along: in memory, or a piece of a file)

// One question on a connection, and its answer: its number, or -1 (the connection's no good), -2: the file couldn't be read
static int once(LvNear *n, const char *method, const char *path, const Body *b, int wait, char *ans, size_t cap) {
  const size_t hn = strlen(path) + 160;
  char *h = malloc(hn);
  if (!h) return -1;
  const int k = snprintf(h, hn, "%s %s HTTP/1.1\r\nHost: vita\r\nUser-Agent: LewdVault-Near/1.0\r\nContent-Length: %lld\r\n\r\n", method, path, b ? b->len : 0);
  int ok = put(n, h, (size_t)k);
  free(h);
  if (ok && b && b->mem) ok = put(n, b->mem, (size_t)b->len);
  else if (ok && b && b->len) {
    uint8_t *m = malloc(CHUNK * 2);
    if (!m) return -1;
    for (long long at = 0; ok && at < b->len;) {
      const size_t w = b->len - at > CHUNK * 2 ? CHUNK * 2 : (size_t)(b->len - at);
      const long r = b->f->read(b->f->u, b->at + (uint64_t)at, m, w);
      if (r != (long)w) { free(m); return -2; }
      // (the other may have said no already: what it says is read, the rest not sent)
      if (lv_near_ready(n->s, 0, 0, NULL)) { ok = 2; break; }
      ok = put(n, m, w);
      at += r;
      if (ok && n->sent) *n->sent += r;
    }
    free(m);
  }
  if (!ok) return -1;
  // (its answer: a few lines, then as many bytes as it says)
  char in[2048];
  size_t have = 0;
  char *end = NULL;
  while (!end) {
    if (have == sizeof in - 1 || !lv_near_ready(n->s, 0, wait * 1000, n->stop)) return -1;
    const long r = (long)recv(n->s, in + have, sizeof in - 1 - have, 0);
    if (r <= 0) return -1;
    have += (size_t)r;
    in[have] = 0;
    end = strstr(in, "\r\n\r\n");
  }
  *end = 0;
  if (strncmp(in, "HTTP/1.", 7)) return -1;
  const int code = atoi(in + 9);
  long long len = 0;
  int keep = 0;
  for (char *l = strstr(in, "\r\n"); l; l = strstr(l + 2, "\r\n")) {
    if (!strncasecmp(l + 2, "Content-Length:", 15)) len = atoll(l + 17);
    if (!strncasecmp(l + 2, "Connection:", 11)) keep = strstr(l + 13, "keep-alive") != NULL;
  }
  size_t o = 0, from = (size_t)(end + 4 - in);
  long long got = 0;
  for (size_t at = from; at < have && got < len; at++, got++) if (o + 1 < cap) ans[o++] = in[at];
  while (got < len) {
    char m[1024];
    if (!lv_near_ready(n->s, 0, QUIET * 1000, n->stop)) return -1;
    const long r = (long)recv(n->s, m, len - got > (long long)sizeof m ? sizeof m : (size_t)(len - got), 0);
    if (r <= 0) return -1;
    for (long q = 0; q < r; q++) if (o + 1 < cap) ans[o++] = m[q];
    got += r;
  }
  if (cap) ans[o] = 0;
  if (!keep || ok == 2) lv_near_close(n);
  return code;
}
static int ask(LvNear *n, const char *method, const char *path, const Body *b, int wait, char *ans, size_t cap) {
  if (cap) ans[0] = 0;
  // (a connection kept from the last question may have been closed at the other end meanwhile: then once more on a new one)
  for (int go = 0; go < 2 && !stopped(n); go++) {
    const int old = n->kept;
    if (!old) {
      if ((n->s = n->open(n->u)) < 0) return -1;
      n->kept = 1;
    }
    const int64_t was = n->sent ? *n->sent : 0;
    const int r = once(n, method, path, b, wait, ans, cap);
    if (r >= 0) return r;
    lv_near_close(n);
    if (n->sent) *n->sent = was;
    if (r == -2 || !old) return r;
  }
  return -1;
}

int lv_near_who(LvNear *n, LvNearWho *w) {
  char a[128];
  memset(w, 0, sizeof *w);
  if (ask(n, "GET", "/near/hello", NULL, 4, a, sizeof a) != 200) return 0;
  return sscanf(a, "LVNEAR1 %d %d %lld", &w->number, &w->open, &w->room) == 3;
}
int lv_near_ask(LvNear *n, int number, int items, long long bytes, const char *token, int wait) {
  char p[200], a[64];
  snprintf(p, sizeof p, "/near/ask?from=%d&n=%d&bytes=%lld&up=%s", number, items, bytes, token);
  const int r = ask(n, "POST", p, NULL, wait, a, sizeof a);
  if (r == 200 && a[0] && strlen(a) < sizeof n->code) { memcpy(n->code, a, strlen(a) + 1); return 1; }
  return r == 403 ? 0 : -1;
}
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void rest(LvNear *n, int ms) { for (; ms > 0 && !stopped(n); ms -= 50) usleep(50 * 1000); }
// (a question that may be put again, as long as there's patience)
static int ask_on(LvNear *n, const char *method, const char *path, const Body *b, char *ans, size_t cap) {
  const double since = now_s();
  for (;;) {
    const int r = ask(n, method, path, b, 30, ans, cap);
    if (r >= 0 || r == -2 || stopped(n) || now_s() - since > n->patience) { if (n->away) *n->away = 0; return r; }
    if (n->away) *n->away = 1;
    rest(n, 1000);
  }
}
int lv_near_have(LvNear *n, const char *lines, size_t len, char *have, int count) {
  char p[64];
  char *a = malloc((size_t)count + 2);
  if (!a) return 0;
  snprintf(p, sizeof p, "/near/have?code=%s", n->code);
  const int ok = ask_on(n, "POST", p, &(Body){.mem = lines, .len = (long long)len}, a, (size_t)count + 2) == 200 && (int)strlen(a) == count;
  if (ok) for (int k = 0; k < count; k++) have[k] = a[k] == '1';
  free(a);
  return ok;
}
int lv_near_plan(LvNear *n, int items, long long bytes) {
  char p[128], a[16];
  snprintf(p, sizeof p, "/near/plan?code=%s&n=%d&bytes=%lld", n->code, items, bytes);
  return ask_on(n, "POST", p, NULL, a, sizeof a) == 200;
}
int lv_near_end(LvNear *n, int sent, int failed) {
  char p[128], a[16];
  snprintf(p, sizeof p, "/near/end?code=%s&sent=%d&failed=%d", n->code, sent, failed);
  return ask(n, "POST", p, NULL, 5, a, sizeof a) == 200;
}

static void field(char **o, const char *key, const char *v) {
  static const char HEX[] = "0123456789ABCDEF";
  *o += sprintf(*o, "&%s=", key);
  for (const unsigned char *p = (const unsigned char *)(v ? v : ""); *p; p++) {
    if (isalnum(*p) || strchr("-_.~", *p)) *(*o)++ = (char)*p;
    else { *(*o)++ = '%'; *(*o)++ = HEX[*p >> 4]; *(*o)++ = HEX[*p & 15]; }
  }
  **o = 0;
}
static size_t len_of(const char *s) { return s ? strlen(s) : 0; }
int lv_near_send(LvNear *n, const LvNearFile *f, char *why, size_t cap) {
  char a[200], small[96];
  if (cap) why[0] = 0;
  const size_t room = 3 * (len_of(f->file) + len_of(f->name) + len_of(f->category) + len_of(f->tags) + len_of(f->collection) + len_of(f->added) + len_of(f->source)) + 512;
  char *path = malloc(room);
  if (!path) return LV_NEAR_UNREAD;
  snprintf(small, sizeof small, "/upload-at?up=%s&code=%s", f->token, n->code);
  if (f->thumb && f->thumb_n) { // (kept there until the file's in: it can do without)
    char p[96];
    snprintf(p, sizeof p, "/near/thumb?up=%s&code=%s", f->token, n->code);
    ask(n, "POST", p, &(Body){.mem = f->thumb, .len = (long long)f->thumb_n}, 10, a, sizeof a);
  }
  long long at = 0, most = 0;
  if (f->size > PIECE && ask(n, "GET", small, NULL, 10, a, sizeof a) == 200) { // (a long one: some of it may be there from the last time)
    const long long k = atoll(a);
    if (k > 0 && k < f->size) at = most = k;
  }
  double moved = now_s();
  enum { ON = 99 };
  int res = ON, steps = 0, broken = 0;
  const int64_t base = n->sent ? *n->sent : 0;
  while (res == ON) {
    if (stopped(n)) { res = LV_NEAR_STOPPED; break; }
    const long long len = f->size - at > PIECE ? PIECE : f->size - at;
    char *o = path;
    o += sprintf(o, "/upload?code=%s&up=%s&at=%lld&total=%lld&nsfw=%d&quality=%d&w=%d&h=%d&duration=%.3f", n->code, f->token, at, f->size, f->nsfw, f->quality, f->width, f->height, f->duration);
    field(&o, "name", f->file);
    field(&o, "orig", f->name);
    field(&o, "category", f->category);
    field(&o, "tags", f->tags);
    field(&o, "collection", f->collection);
    field(&o, "added", f->added);
    field(&o, "source", f->source);
    if (n->sent) *n->sent = base + at;
    const int r = ask(n, "POST", path, &(Body){.f = f, .at = (uint64_t)at, .len = len}, 60, a, sizeof a);
    if (n->away) *n->away = r == -1 && !stopped(n);
    if (r == 200 && !strcmp(a, "piece")) { at += len; if (at > most) { most = at; moved = now_s(); steps = broken = 0; } if (at >= f->size) res = LV_NEAR_REFUSED; }
    else if (r == 200 && !strcmp(a, "already there")) res = LV_NEAR_THERE;
    else if (r == 200) res = LV_NEAR_SENT;
    else if (r == -2) res = LV_NEAR_UNREAD;
    else if (r == 507) res = LV_NEAR_FULL;
    else if (r == 409 && isdigit((unsigned char)a[0]) && steps++ < 8) { const long long k = atoll(a); at = k >= 0 && k <= f->size ? k : 0; }
    else if (r >= 0) { snprintf(why, cap, "%s", a); res = LV_NEAR_REFUSED; }
    else { // (broken off: as soon as it's there again, how much of it had arrived)
      int q = -1;
      while (!stopped(n) && now_s() - moved < n->patience) {
        rest(n, broken < 2 ? 200 : 1000); // (a hiccup, most often: soon the first times)
        broken++;
        if ((q = ask(n, "GET", small, NULL, 10, a, sizeof a)) == 200) break;
      }
      if (q != 200) res = stopped(n) ? LV_NEAR_STOPPED : LV_NEAR_GONE;
      else {
        const long long k = atoll(a);
        at = k > 0 && k <= f->size ? k : 0; // (all of it there, only its end not heard: an empty last piece)
        if (at > most) { most = at; moved = now_s(); broken = 0; }
      }
    }
  }
  if (n->away) *n->away = 0;
  if (n->sent) *n->sent = res == LV_NEAR_SENT || res == LV_NEAR_THERE ? base + f->size : base;
  free(path);
  return res;
}
