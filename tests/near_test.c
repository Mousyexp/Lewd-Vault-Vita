// From one Vita to another (src/core/near.c), against a made-up other one that breaks off, answers late, says no, or is full.
#include "../src/core/near.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int bad;
#define OK(c) do { if (!(c)) { printf("near: line %d: %s\n", __LINE__, #c); bad++; } } while (0)

// The other one: what it has of each file, and how it behaves
static struct {
  int port, sock;
  int cut_every;        // (the connection breaks after this many more bytes of a file: 0, never)
  long long until_cut;
  int gone;             // (nobody's there)
  int lose_last;        // (a finished file's answer never gets back)
  int full, refuse, no; // (507; 500; "no" to being asked)
  int close_each;       // (no connection's kept)
  int calls, conns, pieces, cuts;
  char *got; long long n; int part; // (the file coming; part: not all of it yet)
  int done, dup; char last_query[4096];
  char thumb[64]; int thumb_n;
  int plan_n; long long plan_b; int end_sent, end_failed;
} o;

static void answer(int c, int code, const char *b, int keep) {
  char h[400];
  const int k = snprintf(h, sizeof h, "HTTP/1.1 %d X\r\nContent-Type: text/plain\r\nContent-Length: %zu\r\nConnection: %s\r\n\r\n%s", code, strlen(b), keep ? "keep-alive" : "close", b);
  (void)!send(c, h, (size_t)k, MSG_NOSIGNAL);
}
static int body(int c, long long len, char *into, long long room, int counts, const char *have, size_t nhave) {
  long long got = 0;
  char m[16384];
  while (got < len) {
    long r;
    const char *p = m;
    if (nhave) { r = (long)(nhave < (size_t)(len - got) ? nhave : (size_t)(len - got)); p = have; nhave = 0; }
    else r = (long)recv(c, m, len - got > (long long)sizeof m ? sizeof m : (size_t)(len - got), 0);
    if (r <= 0) return 0;
    if (counts && o.cut_every && (o.until_cut -= r) <= 0) { o.until_cut = o.cut_every; o.cuts++; if (into && got + r / 2 <= room) { memcpy(into + got, p, (size_t)r / 2); o.n += r / 2; } return 0; }
    if (into && got + r <= room) { memcpy(into + got, p, (size_t)r); if (counts) o.n += r; }
    got += r;
  }
  return 1;
}
static long long num(const char *q, const char *key) { char k[32]; snprintf(k, sizeof k, "%s=", key); const char *p = strstr(q, k); return p ? atoll(p + strlen(k)) : -1; }
static void serve(int c) {
  o.conns++;
  for (;;) {
    char in[8192];
    size_t have = 0;
    char *end = NULL;
    while (!end) { const long r = (long)recv(c, in + have, sizeof in - 1 - have, 0); if (r <= 0) return; have += (size_t)r; in[have] = 0; end = strstr(in, "\r\n\r\n"); }
    *end = 0;
    const char *b = end + 4; const size_t bn = have - (size_t)(b - in);
    char *l = strstr(in, "Content-Length:");
    const long long len = l ? atoll(l + 15) : 0;
    char method[8], path[4096];
    if (sscanf(in, "%7s %4095s", method, path) != 2) return;
    o.calls++;
    const int keep = !o.close_each;
    if (!strncmp(path, "/near/hello", 11)) answer(c, 200, "LVNEAR1 4821 1 123456789", keep);
    else if (!strncmp(path, "/near/ask", 9)) { usleep(300 * 1000); if (o.no) answer(c, 403, "No", keep); else answer(c, 200, "777123", keep); }
    else if (!strstr(path, "code=777123")) { body(c, len, NULL, 0, 0, b, bn); answer(c, 403, "Wrong pair code", keep); }
    else if (!strncmp(path, "/near/have", 10)) {
      char *lines = calloc(1, (size_t)len + 1), a[600]; int k = 0;
      if (!body(c, len, lines, len, 0, b, bn)) { free(lines); return; }
      for (char *p = lines; *p; ) { char *e = strchr(p, '\n'); if (!e) break; *e = 0; a[k++] = strstr(p, "\told") ? '1' : '0'; p = e + 1; }
      a[k] = 0; free(lines);
      answer(c, 200, a, keep);
    }
    else if (!strncmp(path, "/near/thumb", 11)) { if (!body(c, len, o.thumb, sizeof o.thumb, 0, b, bn)) return; o.thumb_n = (int)len; answer(c, 200, "ok", keep); }
    else if (!strncmp(path, "/near/plan", 10)) { o.plan_n = (int)num(path, "&n"); o.plan_b = num(path, "bytes"); answer(c, 200, "ok", keep); }
    else if (!strncmp(path, "/near/end", 9)) { o.end_sent = (int)num(path, "sent"); o.end_failed = (int)num(path, "failed"); answer(c, 200, "ok", keep); }
    else if (!strncmp(path, "/upload-at?", 11)) { char a[32]; snprintf(a, sizeof a, "%lld", o.part ? o.n : 0LL); answer(c, 200, a, keep); }
    else if (!strncmp(path, "/upload?", 8)) {
      const long long at = num(path, "&at"), total = num(path, "total");
      snprintf(o.last_query, sizeof o.last_query, "%s", path);
      if (o.full || o.refuse) { if (o.refuse) body(c, len, NULL, 0, 0, b, bn); answer(c, o.full ? 507 : 500, o.full ? "Not enough room" : "It couldn't be added", 0); if (o.full) { struct timespec t = {0, 200000000}; nanosleep(&t, NULL); } return; }
      if (at == 0) { if (o.dup) { body(c, len, NULL, 0, 0, b, bn); answer(c, 200, "already there", keep); continue; } free(o.got); o.got = malloc((size_t)total + 1); o.n = 0; o.part = 1; }
      if (at != o.n) { body(c, len, NULL, 0, 0, b, bn); char a[32]; snprintf(a, sizeof a, "%lld", o.n); answer(c, 409, a, keep); continue; }
      o.pieces++;
      if (!body(c, len, o.got + at, total - at, 1, b, bn)) return;
      if (at + len < total) { answer(c, 200, "piece", keep); continue; }
      o.done++; o.part = 0;
      if (o.lose_last) { o.lose_last = 0; o.dup = 1; return; }
      answer(c, 200, "ok", keep);
    }
    else answer(c, 404, "Nothing here", keep);
    if (!keep) return;
  }
}
static void *one(void *u) { const int c = (int)(long)u; serve(c); shutdown(c, SHUT_RDWR); close(c); return NULL; }
static void *others(void *u) {
  (void)u;
  for (;;) {
    const int c = accept(o.sock, NULL, NULL);
    if (c < 0) return NULL;
    if (o.gone) { close(c); continue; }
    pthread_t t;
    pthread_create(&t, NULL, one, (void *)(long)c);
    pthread_detach(t);
  }
}
static int way(void *u) {
  (void)u;
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((unsigned short)o.port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  lv_near_blocking(s, 0);
  (void)!connect(s, (struct sockaddr *)&a, sizeof a);
  if (lv_near_connected(s, 2000, NULL)) return s;
  close(s);
  return -1;
}

static uint8_t *file; static long long file_n; static int unread_after = -1;
static long rd(void *u, uint64_t at, uint8_t *b, size_t n) { (void)u; if (unread_after >= 0 && at >= (uint64_t)unread_after) return 0; if (at + n > (uint64_t)file_n) n = (size_t)((uint64_t)file_n - at); memcpy(b, file + at, n); return (long)n; }
static volatile int stop, away;
static volatile int64_t sent;
static void *stops(void *u) { usleep((unsigned)(long)u * 1000); stop = 1; return NULL; }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int send_it(LvNear *n, const LvNearFile *f, char *why) {
  sent = 0; o.done = 0; o.cuts = 0; o.pieces = 0; o.until_cut = o.cut_every;
  return lv_near_send(n, f, why, 100);
}

int main(void) {
  o.sock = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t al = sizeof a;
  if (bind(o.sock, (struct sockaddr *)&a, sizeof a) || listen(o.sock, 8)) { printf("near: no socket to test with: skipped\n"); return 0; }
  getsockname(o.sock, (struct sockaddr *)&a, &al);
  o.port = ntohs(a.sin_port);
  pthread_t t;
  pthread_create(&t, NULL, others, NULL);
  file_n = 11 * 1024 * 1024 + 12345;
  file = malloc((size_t)file_n);
  for (long long k = 0; k < file_n; k++) file[k] = (uint8_t)(k * 2654435761u >> 13);
  LvNear n = {.open = way, .stop = &stop, .patience = 6, .sent = &sent, .away = &away, .s = -1};
  char why[100];

  // who, may I, which
  LvNearWho w;
  OK(lv_near_who(&n, &w) && w.number == 4821 && w.open == 1 && w.room == 123456789);
  o.no = 1; OK(lv_near_ask(&n, 1234, 3, 99, "tok", 5) == 0 && !n.code[0]);
  o.no = 0; OK(lv_near_ask(&n, 1234, 3, 99, "tok", 5) == 1 && !strcmp(n.code, "777123"));
  const char lines[] = "2026-01-01T00:00:00Z\tnew one.png\n2026-01-01T00:00:00Z\told.png\n2026-01-02T00:00:00Z\t\xe6\x97\xa5.png\n";
  char have[3] = {9, 9, 9};
  OK(lv_near_have(&n, lines, strlen(lines), have, 3) && !have[0] && have[1] == 1 && !have[2]);
  OK(!lv_near_have(&n, lines, strlen(lines), have, 4)); // (an answer that isn't as long as the question isn't one)
  OK(lv_near_plan(&n, 2, 5000000000LL) && o.plan_n == 2 && o.plan_b == 5000000000LL);
  OK(o.conns == 1); // (all over one connection)

  // a file, its details and its small picture
  LvNearFile f = {.file = "000001_x.mp4", .name = "a b&c \xe6\x97\xa5.mp4", .category = "Cats/Dogs", .tags = "one two+three", .collection = "Set, A", .added = "2026-10-16T09:00:00Z", .source = "https://example.test/?a=1&b=2",
                  .nsfw = 3, .quality = 2, .width = 640, .height = 360, .duration = 12.5, .size = file_n, .token = "abc123", .read = rd, .thumb = (const uint8_t *)"small", .thumb_n = 5};
  OK(send_it(&n, &f, why) == LV_NEAR_SENT && o.done == 1 && o.n == file_n && !memcmp(o.got, file, (size_t)file_n) && o.pieces == 3 && sent == file_n && !away);
  OK(o.thumb_n == 5 && !memcmp(o.thumb, "small", 5));
  OK(strstr(o.last_query, "&name=000001_x.mp4&orig=a%20b%26c%20%E6%97%A5.mp4&category=Cats%2FDogs&tags=one%20two%2Bthree&collection=Set%2C%20A&added=2026-10-16T09%3A00%3A00Z&source=https%3A%2F%2Fexample.test%2F%3Fa%3D1%26b%3D2"));
  OK(strstr(o.last_query, "nsfw=3&quality=2&w=640&h=360&duration=12.500"));

  // the connection breaks every few megabytes: carried on from there, not sent twice
  f.thumb = NULL;
  o.cut_every = 3 * 1024 * 1024 + 77;
  OK(send_it(&n, &f, why) == LV_NEAR_SENT && o.done == 1 && !memcmp(o.got, file, (size_t)file_n) && o.cuts >= 3 && sent == file_n);
  o.cut_every = 0;
  // (what's there of it from another time: only the rest is sent)
  o.n = 5000000; o.part = 1; memcpy(o.got, file, 5000000);
  OK(send_it(&n, &f, why) == LV_NEAR_SENT && !memcmp(o.got, file, (size_t)file_n) && o.pieces == 2 && sent == file_n);
  // no connection's kept from one question to the next
  o.close_each = 1;
  OK(send_it(&n, &f, why) == LV_NEAR_SENT && !memcmp(o.got, file, (size_t)file_n) && o.pieces == 3);
  o.close_each = 0;
  // (one kept that the other has closed meanwhile)
  lv_near_who(&n, &w);
  shutdown(n.s, SHUT_RDWR);
  OK(lv_near_who(&n, &w));
  // the last answer lost: it's asked, and found to be there
  f.size = 100000;
  o.lose_last = 1;
  OK(send_it(&n, &f, why) == LV_NEAR_THERE && o.done == 1 && sent == 100000);
  o.dup = 0;
  // full, refused, not readable, stopped, gone
  f.size = file_n;
  o.full = 1; OK(send_it(&n, &f, why) == LV_NEAR_FULL); o.full = 0;
  f.size = 1000;
  o.refuse = 1; OK(send_it(&n, &f, why) == LV_NEAR_REFUSED && !strcmp(why, "It couldn't be added")); o.refuse = 0;
  // (one that breaks off again and again and never gets any further: given up, not tried for ever)
  o.cut_every = 200; n.patience = 3; { const double was = now_s(); OK(send_it(&n, &f, why) == LV_NEAR_SENT || now_s() - was < 8); } o.cut_every = 0; n.patience = 6;
  f.size = file_n;
  unread_after = 6000000; OK(send_it(&n, &f, why) == LV_NEAR_UNREAD && sent == 0); unread_after = -1;
  f.size = 1000; OK(send_it(&n, &f, why) == LV_NEAR_SENT && o.done == 1); // (and the next one goes on as if nothing had been)
  o.gone = 1; lv_near_close(&n);
  double at = now_s();
  n.patience = 2; OK(send_it(&n, &f, why) == LV_NEAR_GONE); OK(now_s() - at < 6);
  n.patience = 60; at = now_s();
  pthread_create(&t, NULL, stops, (void *)500L);
  OK(send_it(&n, &f, why) == LV_NEAR_STOPPED); OK(now_s() - at < 2);
  pthread_join(t, NULL);
  stop = 0; o.gone = 0;
  OK(lv_near_end(&n, 12, 1) && o.end_sent == 12 && o.end_failed == 1);
  lv_near_close(&n);
  shutdown(o.sock, SHUT_RDWR); close(o.sock);
  free(file); free(o.got);
  if (!bad) printf("near: all good\n");
  return bad != 0;
}
