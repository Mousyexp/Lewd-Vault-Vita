// The Browser's downloads: libcurl over the Vita's network, with HTTPS checked against Mozilla's
// list of authorities (app0:cacert.pem), compressed answers accepted and connections kept open
// between requests (each thread keeps its own handle).
#pragma once
#include <stddef.h>
#include <stdint.h>

int lv_net_init(void); // 0 when the network is up (libcurl too: slow the first time, for worker threads)
int lv_net_base(void);
// The base started on a thread of its own, now; returns at once (the drawing thread never waits for it).
void lv_net_warm(void); // the Vita's network only (quick): the online light, the Wi-Fi page's server
int lv_net_online(void); // 1 when connected (Wi-Fi)
int lv_net_signal(void); // (how well it's heard, in percent; below 0: not known)
extern volatile unsigned lv_net_in, lv_net_out; // (all the bytes that came, and that went, since the start: they go round at 4 GB, only a difference of two says anything)
// How the certificate list went ('certificates: all 140 read', or what failed): the log and reports
const char *lv_net_ca_status(void);
// The bytes of the transfer that reports through progress: how far, and of how many (0: not known)
void lv_http_progress_bytes(volatile float *p, int64_t *now, int64_t *total);
void lv_http_progress_say(volatile float *p, int64_t now, int64_t total); // (by whoever counts them itself)
// Clear any recorded progress entry for p (both byte counters and *p itself).
void lv_http_progress_reset(volatile float *p);
// Connections are shared by all of them: each request is given one that's open to where it goes, if there
// is one nobody's using, and leaves it open for the next, whichever thread's. So are the names looked up,
// the TLS sessions and the cookies.
typedef struct LvHttp LvHttp; // (who asks: one for each thread)
LvHttp *lv_http_new(void);
void lv_http_set_referer(LvHttp *h, const char *url); // (sent with each request until set again; NULL or "": none)
#define LV_WHY 120
void lv_http_set_bearer(const char *host, const char *token); // (said with whatever that host is asked over https from now on, its "Authorization: Bearer"; NULL: no more)
char *lv_http_why(LvHttp *h); // (LV_WHY bytes of this one's own, for what went wrong with something it was used for)
int lv_http_passing(const LvHttp *h); // (what went wrong with its last one may be over in a while: no way through to the site, or it's too busy)
// All it fetches or sends from now on is for later (a save, a sync): it gives way, a quarter of a megabyte
// a second at most, while a video that's being watched is still coming over the same Wi-Fi.
void lv_http_set_later(LvHttp *h, int on);
int lv_http_later(const LvHttp *h);
extern volatile int lv_net_watching; // (how many such videos are coming now: media/stream.c says)
extern void (*volatile lv_net_tell)(const char *what, const char *of); // (each thread's requests as they begin and end, told to whoever keeps a trail: core/trail.h)
void lv_http_free(LvHttp *h);
// (A connection nobody has used for a minute is closed: each is a socket, its TLS state and its buffers.)
void lv_net_close(void); // every one that's idle, now
int lv_net_idle(const char *url); // how many threads could ask there this moment on a connection that's open already
// After the Vita wakes up: no connection from before is used again.
void lv_net_reset(void);
// GET into memory (malloc'd, NUL-terminated). Returns the HTTP status (200...), or -1 when nothing
// came back; *err gets a short reason. Stops at max bytes, or when *cancel turns non-zero;
// *progress (0..1) follows the download when the size is known.
int lv_http_get(LvHttp *h, const char *url, uint8_t **out, size_t *n, size_t max, volatile int *cancel,
                volatile float *progress, const char **err);
// What h's next lv_http_gets bring, told as it comes (NULL: no more of that): b is where it all goes, n of its `all`
// bytes are there. Not an answer that doesn't say how long it is, nor one that isn't a 200. b NULL: those bytes are
// about to go, don't read them once this is back. On whichever thread reads that server; quick, please.
void lv_http_set_comes(LvHttp *h, void (*comes)(void *u, const uint8_t *b, size_t n, size_t all), void *u);
// The same into a file (big ones never have to fit in memory); *n gets its size.
int lv_http_get_file(LvHttp *h, const char *url, const char *path, size_t *n, size_t max, volatile int *cancel,
                     volatile float *progress, const char **err);

// A request with a method, headers and a body (Google Drive's API). The body is in memory, or a piece
// of a file (uploads in parts); the answer's Location header can be kept (resumable uploads).
typedef struct {
  const char *method;         // NULL: GET, or POST with a body
  const char *const *headers; // "Name: value" ..., NULL-terminated (or NULL)
  const void *body;
  size_t body_len;
  const char *body_path;      // (or the body from this file: body_n bytes from body_off; with body before them, if there is one, and tail after)
  uint64_t body_off, body_n;
  const void *tail;
  size_t tail_len;
  char *location;             // (the Location header goes here, if any)
  size_t location_cap;
  int64_t *took;              // (308, an upload in parts: how much of the file the server has by now, from its Range header; 0: nothing, or it didn't say)
  void (*tap)(void *u, uint64_t at, const uint8_t *b, size_t n); // (each piece of the file as it goes by, on its way up or into the file at path: from where in it)
  void *tap_u;
} LvReq;
int lv_http_req(LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err);
// The answer into a file, all of it (200) or as much as came: *n, in and out, is how much of it is there
// already. Broken off, it's picked up where it stopped, for up to minutes (-2: this can't be added to
// what's there: another file by now, or it's gone).
int lv_http_req_file(LvHttp *h, const char *url, const LvReq *rq, const char *path, size_t *n, volatile int *cancel,
                     volatile float *progress, const char **err);

// Several at once, on one thread: added while there's room, then taken as each is over, in whatever order.
//   while (lv_many_room(m) && next(&it)) lv_many_add(m, it->url, NULL, 4 << 20, NULL, it);
//   if (lv_many_next(m, 100, &g)) { ...; free(g.b); }
// A site that says it's too many is asked one at a time for a while. What answers 429 or 5xx is asked for
// once more after a second, as lv_http_get does.
typedef struct LvMany LvMany;
typedef struct {
  void *tag;
  int st;               // (as lv_http_get)
  uint8_t *b; size_t n; // (malloc'd, NUL-terminated, or NULL)
  char err[96];
  int again, wait;      // (it broke, or was too busy: worth asking once more; in how many seconds, when it said)
  int other;            // (a part of a file: not the one asked for)
  int big;              // (more than it may be: no less the next time)
} LvGot;
LvMany *lv_many_new(int most); // (four at most)
size_t lv_many_had(const LvMany *m, const void *tag); // (how much of that one has come so far, kept in memory)
void lv_many_free(LvMany *m);  // (what's under way is let go of)
void lv_many_set_later(LvMany *m, int on);
void lv_many_set_apart(LvMany *m, int on); // (each of them to another site: none waits for the first to be connected, nor for what another site said)
int lv_many_room(const LvMany *m);    // how many more may be added now
int lv_many_running(const LvMany *m); // how many haven't been taken yet
int lv_many_add(LvMany *m, const char *url, const char *referer, size_t max, volatile int *cancel, void *tag); // 1 when it's added
// (as lv_http_req; with a path, a 2xx answer goes into that file, not into b. rq is the caller's, there until it's over)
int lv_many_req(LvMany *m, const char *url, const char *referer, const LvReq *rq, const char *path, size_t max, volatile int *cancel, void *tag);
int lv_many_wait(LvMany *m, const char *url, const LvReq *rq, size_t max, volatile int *cancel, void *tag); // (the same, from a place known to be slow to answer: up to 40 seconds without a word)
// 1 and one of them, over; 0: none yet, after ms at most (sooner when there's room for another).
int lv_many_next(LvMany *m, int ms, LvGot *g);
void lv_many_stop(LvMany *m, const void *tag); // (that one's let go of: lv_many_next won't tell of it)

// A big file, its bytes handed over as they come, on the thread that's in lv_many_next: from `from` on, up to
// `to` (not counted in; 0: to its end).
//   begins: before the first of them: where they are from, how long the whole file is (0: it isn't said),
//           whether the site sends parts of files (part 0: it sent all of it, from its start) and the address
//           it went on to. 0: not wanted after all
//   comes: the next n of them. 0: that's enough, it's broken off
// While *ease (or NULL) they come at half a megabyte a second at most. st then: 206 (200: a whole file).
typedef struct {
  int (*begins)(void *u, int64_t at, int64_t all, int part, const char *url);
  int (*comes)(void *u, const uint8_t *b, size_t n);
  void *u;
  volatile int *ease;
} LvFlow;
int lv_many_flow(LvMany *m, const char *url, const char *referer, int64_t from, int64_t to, const LvFlow *f, volatile int *cancel, void *tag); // (as lv_many_add; f is the caller's, there until it's over)
void lv_many_hold(LvMany *m, const void *tag, int on); // (nothing more of it for now; its connection stays open. comes may be called in here as it goes on)
