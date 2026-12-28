// The pages of a comic that's read from its site (src/screens/comic_pages.c), on a made-up site: the page shown comes
// first, one turned past is let go of, a picture is made while its file is still coming, and whatever goes wrong (it
// breaks off, isn't the kind its address says, one of E-Hentai's servers is dead, there's no memory) the reader gets
// every page it waits for, or is told why not. Then an hour of somebody turning pages at random, in some seconds.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/media/image.h"
#include "../src/core/manga.h"
#include "../src/core/net.h"
#define flag_set(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define flag_get(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define LOG(...) ((void)0)
enum { W = 960, H = 544, LD_COMIC = 0 };
static volatile int worker_run = 1, short_of_memory;
static uint64_t sceKernelGetProcessTimeWide(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static int lock_now(pthread_mutex_t *m) { return pthread_mutex_trylock(m) == 0; }
static int heap_room(size_t n) { (void)n; return !__atomic_load_n(&short_of_memory, __ATOMIC_RELAXED); }
static void pin_to_core(int k) { (void)k; }
static void load_took(int what, uint64_t since) { (void)what; (void)since; }
static void rd_box(int how, float tall, int *w, int *h) { (void)how; (void)tall; *w = W; *h = H; }
static int lean(void) { return 0; }

static int bad;
static pthread_mutex_t say = PTHREAD_MUTEX_INITIALIZER;
#define CHECK(c, ...) do { if (!(c)) { pthread_mutex_lock(&say); printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fflush(stdout); if (++bad > 20) exit(1); pthread_mutex_unlock(&say); } } while (0)

// ----- the made-up site: page n is a JPEG 64 + n wide, so that it's known which one came -----
enum { PAGES = 90 };
static uint8_t *pic[PAGES]; static size_t picn[PAGES];
static uint8_t *strip; static size_t stripn;
static volatile int site_ms = 1, site_kb = 4, breaks, busy, dead; // (its answer takes that long, so much comes every tenth of that; of a hundred: that break off, are busy, are of a dead server)
static volatile int asked, over, stopped, most_at_once, most_eh, waits_shown;
static unsigned dice(unsigned n) { static unsigned s = 1; static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&m); s = s * 1103515245 + 12345; const unsigned r = (s >> 8) % n; pthread_mutex_unlock(&m); return r; }
static uint8_t *make(int w, int h, size_t *n) {
  LvPixels p = {malloc((size_t)w * h * 4), w, h};
  for (int k = 0; k < w * h; k++) { p.rgba[k * 4] = k * 7; p.rgba[k * 4 + 1] = k / w; p.rgba[k * 4 + 2] = ((unsigned)k * k) >> 6; p.rgba[k * 4 + 3] = 255; }
  uint8_t *b = lv_encode_jpeg(&p, 90, n);
  free(p.rgba);
  return b;
}
// What an address answers: 200 and *b, or 404 .. "x://g/12.webp" a gallery's (its real kind goes by its number), "x://m/12" any
// other site's, "x://e/12" E-Hentai's page of a picture, "x://p/12/1" that picture on its server 1, "x://s/0" a webtoon's strip
static int answer(const char *url, const uint8_t **b, size_t *n, char *html, size_t cap) {
  int k = 0, server = 0; char end[16] = "";
  if (sscanf(url, "x://g/%d.%15[a-z]", &k, end) == 2) { if (k >= PAGES || strcmp(end, k % 7 == 3 ? "webp" : k % 11 == 5 ? "png" : "jpg")) return 404; }
  else if (sscanf(url, "x://e/%d", &k) == 1) {
    const char *nl = strstr(url, "nl="); server = nl ? atoi(nl + 3) : 0;
    if (k >= PAGES) return 404;
    snprintf(html, cap, "<html><img id=\"img\" src=\"x://p/%d/%d\"><a onclick=\"return nl('%d')\">", k, server, server + 1);
    *b = (uint8_t *)html; *n = strlen(html); return 200;
  } else if (sscanf(url, "x://p/%d/%d", &k, &server) == 2) { if (k >= PAGES || (server == 0 && k % 5 == 2)) return 503; } // (its first server's dead for some)
  else if (strstr(url, "x://s/")) { *b = strip; *n = stripn; return 200; }
  else if (sscanf(url, "x://m/%d", &k) != 1 || k >= PAGES) return 404;
  *b = pic[k]; *n = picn[k];
  return 200;
}
typedef struct { int on, st, held, begun, said; char url[700], html[200]; const void *tag; const LvFlow *f; const uint8_t *b; size_t n, at, ends; uint64_t from; } Rq;
struct LvMany { int most, up; Rq q[4]; };
LvMany *lv_many_new(int most) { LvMany *m = calloc(1, sizeof *m); m->most = most; return m; }
void lv_many_free(LvMany *m) { free(m); }
int lv_many_running(const LvMany *m) { int n = 0; for (int k = 0; k < 4; k++) n += m->q[k].on; return n; }
int lv_many_room(const LvMany *m) { return m->most - lv_many_running(m); }
static int rq_add(LvMany *m, const char *url, const void *tag, const LvFlow *f, size_t from) {
  if (lv_many_room(m) < 1) return 0;
  int k = 0, eh = 0;
  while (m->q[k].on) k++;
  for (int i = 0; i < 4; i++) { CHECK(!m->q[i].on || strcmp(m->q[i].url, url), "%s is asked for twice", url); CHECK(!m->q[i].on || m->q[i].tag != tag, "%s: two requests of one file", url); }
  Rq *q = &m->q[k];
  memset(q, 0, sizeof *q);
  snprintf(q->url, sizeof q->url, "%s", url);
  q->on = 1; q->tag = tag; q->f = f; q->from = sceKernelGetProcessTimeWide() + flag_get(site_ms) * (500 + dice(1000));
  q->st = answer(url, &q->b, &q->n, q->html, sizeof q->html);
  if (q->b == (uint8_t *)q->html) q->n = strlen(q->html);
  if ((int)dice(100) < flag_get(busy)) q->st = 503;
  q->ends = q->st == 200 && f && (int)dice(100) < flag_get(breaks) ? from + dice((unsigned)(q->n - from) + 1) : q->n;
  q->at = f && dice(4) ? from : 0; // (a server that doesn't go on where it's asked to sends all of it again)
  for (int i = 0; i < 4; i++) eh += m->q[i].on && (strstr(m->q[i].url, "x://e/") || strstr(m->q[i].url, "x://p/"));
  flag_set(asked, asked + 1);
  if (lv_many_running(m) > most_at_once) most_at_once = lv_many_running(m);
  if (eh > most_eh) most_eh = eh;
  return 1;
}
int lv_many_req(LvMany *m, const char *url, const char *ref, const LvReq *rq, const char *path, size_t max, volatile int *cancel, void *tag) { (void)ref; (void)rq; (void)path; (void)max; (void)cancel; return rq_add(m, url, tag, NULL, 0); }
int lv_many_flow(LvMany *m, const char *url, const char *ref, int64_t from, int64_t to, const LvFlow *f, volatile int *cancel, void *tag) { (void)ref; (void)to; (void)cancel; return rq_add(m, url, tag, f, (size_t)from); }
void lv_many_stop(LvMany *m, const void *tag) { for (int k = 0; k < 4; k++) if (m->q[k].on && m->q[k].tag == tag) { m->q[k].on = 0; stopped++; } }
void lv_many_hold(LvMany *m, const void *tag, int on) { for (int k = 0; k < 4; k++) if (m->q[k].on && m->q[k].tag == tag) m->q[k].held = on; }
static int rq_over(Rq *q, LvGot *g, int st, const char *why) {
  memset(g, 0, sizeof *g);
  g->tag = (void *)q->tag; g->st = st; g->again = st != 200 && st != 404; snprintf(g->err, sizeof g->err, "%s", why);
  if (st == 200 && !q->f) { g->b = malloc(q->n + 1); memcpy(g->b, q->b, q->n); g->b[q->n] = 0; g->n = q->n; }
  q->on = 0; over++;
  return 1;
}
int lv_many_next(LvMany *m, int ms, LvGot *g) {
  const uint64_t until = sceKernelGetProcessTimeWide() + ms * 1000;
  memset(g, 0, sizeof *g);
  do {
    for (int i = 0, k = dice(4); i < 4; i++, k = (k + 1) % 4) {
      Rq *q = &m->q[k];
      if (!q->on || q->held || sceKernelGetProcessTimeWide() < q->from) continue;
      if (q->st != 200) return rq_over(q, g, q->st, q->st == 404 ? "It isn't there" : "The site is busy");
      if (!q->f) return rq_over(q, g, 200, "");
      if (!q->begun) { q->begun = 1; q->said = dice(8) != 0; if (!q->f->begins(q->f->u, (int64_t)q->at, q->said ? (int64_t)q->n : 0, q->at > 0, q->url)) return rq_over(q, g, 200, "The download was refused"); }
      size_t n = 1 + dice((unsigned)flag_get(site_kb) * 2048);
      if (n > q->ends - q->at) n = q->ends - q->at;
      if (n && !q->f->comes(q->f->u, q->b + q->at, n)) return rq_over(q, g, 200, "No room for it");
      q->at += n; q->from = sceKernelGetProcessTimeWide() + flag_get(site_ms) * 100;
      if (q->at >= q->ends) return rq_over(q, g, q->ends < q->n ? 0 : 200, q->ends < q->n ? "The connection broke off" : "");
    }
    if (ms) usleep(50);
  } while (sceKernelGetProcessTimeWide() < until);
  return 0;
}
struct LvHttp { int x; };
LvHttp *lv_http_new(void) { return calloc(1, sizeof(LvHttp)); }
void lv_http_free(LvHttp *h) { free(h); }
int lv_http_req(LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err) {
  (void)h; (void)rq; (void)max;
  const uint8_t *b; char html[200]; size_t len;
  for (int k = 0, ms = flag_get(site_ms); k < ms * 10; k++) { usleep(100); if (cancel && flag_get(*cancel)) { *err = "Stopped"; return -1; } }
  if (answer(url, &b, &len, html, sizeof html) != 200) { *err = "It isn't there"; return 404; }
  *out = malloc(len + 1); memcpy(*out, b, len); (*out)[len] = 0; *n = len;
  return 200;
}
#ifndef LOG
#define LOG(...) do { } while (0)
#endif
#include "../src/app/aside.c"
#include "../src/screens/comic_pages.c"
static int lc_file(const PgWant *w, uint8_t **b, size_t *n) { // (a page that's in the vault: the card fails as often as a download breaks off)
  usleep(200 + dice(1000));
  if (w->page < 0 || w->page >= PAGES || (int)dice(100) < flag_get(breaks)) return 0;
  *b = malloc(picn[w->page]); memcpy(*b, pic[w->page], *n = picn[w->page]);
  return 1;
}

// ----- the reader -----
enum { SITE_G, SITE_M, SITE_E, SITE_S, SITE_CARD };
static int site, seq = 1, page, dir = 1, here[PAGES], failed[PAGES]; // (here: that page's picture has been handed over; failed: it was said that it can't be had, when)
static uint64_t failed_at[PAGES];
static int src_of(int s) { if (s == SITE_CARD) return PG_CARD; for (int k = 0; k < MS_N; k++) if (LV_MSRC[k].family == (s == SITE_G ? MF_GALLERY : s == SITE_E ? MF_EHENTAI : s == SITE_S ? MF_SERIES : MF_MANGADEX)) return k; return 0; }
static void url_of(int k, char *out, size_t cap) {
  if (site == SITE_G) snprintf(out, cap, "x://g/%d.jpg", k); // (they're all said to be what the first one is)
  else if (site == SITE_E) snprintf(out, cap, "x://e/%d", k);
  else if (site == SITE_S) snprintf(out, cap, "x://s/%d#lvband=%d,300,3000", k / 10, k % 10);
  else if (site == SITE_CARD) out[0] = 0;
  else snprintf(out, cap, "x://m/%d", k);
}
// (as manga_ui.c's mg_ask_pages: the page shown, those around it, then the files of eight more)
static void ask(void) {
  static PgWant w[PG_WANTS];
  static const int AT[5] = {0, 1, 2, -1, 3};
  int n = 0, shown = 0;
  memset(w, 0, sizeof w);
  for (int k = 0; k < 5 + 5; k++) {
    const int p = page + (k < 5 ? AT[k] : k - 1) * dir;
    if (p < 0 || p >= PAGES || (k < 5 && (here[p] || (failed[p] && sceKernelGetProcessTimeWide() - failed_at[p] < 3000)))) continue;
    w[n].page = p; w[n].seq = seq; w[n].src = src_of(site); w[n].pic = k < 5;
    url_of(p, w[n].url, sizeof w[n].url);
    if (k < 5 && (k < 1)) shown++;
    n++;
  }
  pg_want(w, n, shown);
}
static void take(void) {
  for (PgDone d; pg_take(&d);) {
    CHECK(d.of.seq == seq && d.of.page >= 0 && d.of.page < PAGES, "a page of another chapter: %d of %d", d.of.page, d.of.seq);
    CHECK(d.px.rgba || d.err[0], "page %d: no picture, and nothing said", d.of.page);
    const int near = (d.of.page - page) * dir;
    CHECK(near >= -1 && near <= 3, "page %d is handed over at %d", d.of.page, page);
    CHECK(!here[d.of.page], "page %d comes twice", d.of.page);
    if (d.px.rgba) {
      CHECK(site == SITE_S ? d.own == 120 : d.own == 64 + d.of.page, "page %d is another one: %d wide", d.of.page, d.own);
      here[d.of.page] = 1; failed[d.of.page] = 0;
    } else { failed[d.of.page]++; failed_at[d.of.page] = sceKernelGetProcessTimeWide(); }
    free(d.px.rgba);
  }
}
static int wait_for(int p, int ms) { // (until it's here; how long that took, or -1. After three failures the site's better: no page may need luck to come)
  const uint64_t t = sceKernelGetProcessTimeWide();
  const int br = breaks, bu = busy, had = failed[p];
  while (!here[p] && sceKernelGetProcessTimeWide() - t <= (uint64_t)ms * 1000) { ask(); take(); if (failed[p] >= had + 3) { flag_set(breaks, 0); flag_set(busy, 0); } usleep(300); }
  flag_set(breaks, br); flag_set(busy, bu);
  return here[p] ? (int)((sceKernelGetProcessTimeWide() - t) / 1000) : -1;
}
static void open_at(int s, int p) { site = s; seq++; page = p; dir = 1; memset(here, 0, sizeof here); memset(failed, 0, sizeof failed); }
static int files(int state) { int n = 0; pthread_mutex_lock(&pgmx); for (int k = 0; k < PG_FILES; k++) n += pg_file[k].state == state; pthread_mutex_unlock(&pgmx); return n; }
static size_t held(void) { size_t n = 0; pthread_mutex_lock(&pgmx); for (int k = 0; k < PG_FILES; k++) n += pg_file[k].b ? pg_file[k].cap : 0; pthread_mutex_unlock(&pgmx); return n; }
static void shed(void) { for (int k = 0; k < 200 && held(); k++) { pg_shed(); usleep(500); } } // (it never waits: tried again while a thread's in there)
static void close_it(void) {
  pg_want(NULL, 0, 0);
  for (int k = 0; k < 4000 && (files(PF_COMING) || files(PF_LEFT)); k++) usleep(500);
  CHECK(!files(PF_COMING) && !files(PF_LEFT), "closed, and %d still coming, %d let go of but there", files(PF_COMING), files(PF_LEFT));
  PgDone d;
  CHECK(!pg_take(&d), "closed, and page %d comes", d.of.page);
}
int main(int argc, char **argv) {
  const int secs = argc > 1 ? atoi(argv[1]) : 3;
  setvbuf(stdout, NULL, _IOLBF, 0);
  for (int k = 0; k < PAGES; k++) pic[k] = make(64 + k, 300 + k % 13 * 40, &picn[k]);
  strip = make(120, 3000, &stripn);
  // every kind of site, read to its end: each page comes, and is that page
  for (int s = SITE_G; s <= SITE_CARD; s++) {
    open_at(s, 0);
    for (; page < (s == SITE_S ? 30 : 40); page++) { const int t = wait_for(page, 8000); CHECK(t >= 0, "site %d: page %d doesn't come (%d failed)", s, page, failed[page]); }
    close_it();
  }
  CHECK(most_at_once <= PG_AT_ONCE && most_eh <= 2, "%d at once, %d of E-Hentai's", most_at_once, most_eh);
  // the page shown comes before those that were on their way already, and it's made as it comes
  flag_set(site_ms, 8); flag_set(site_kb, 1);
  open_at(SITE_M, 10); wait_for(10, 8000);
  usleep(20000); ask();
  page = 60;
  { ask(); const int t = wait_for(60, 8000); int others = 0; for (int k = 61; k < 64; k++) others += here[k]; CHECK(t >= 0 && !others, "page 60 after %d ms, %d of the next before it", t, others); }
  // turned past while it's coming: let go of at once, and nothing of it's handed over (take() looks)
  for (int k = 0; k < 40; k++) { page = 5 + k * 7 % 80; ask(); take(); usleep(3000); }
  CHECK(wait_for(page, 8000) >= 0, "page %d doesn't come after all that", page);
  close_it();
  flag_set(site_ms, 1); flag_set(site_kb, 4);
  // a page that isn't there: said once, then again only when it's asked for again; the others come
  open_at(SITE_M, PAGES - 1);
  { PgWant w[2]; memset(w, 0, sizeof w); w[0].page = 3; w[0].seq = seq; w[0].pic = 1; w[0].src = src_of(SITE_M); snprintf(w[0].url, sizeof w[0].url, "x://m/999"); w[1] = w[0]; w[1].page = 4; snprintf(w[1].url, sizeof w[1].url, "x://m/4");
    page = 3; pg_want(w, 2, 1);
    int no = 0, yes = 0; PgDone d;
    for (int k = 0; k < 600; k++) { while (pg_take(&d)) { if (d.px.rgba) yes += d.of.page == 4; else { no += d.of.page == 3; CHECK(!strcmp(d.err, "It isn't there"), "why not: %s", d.err); } free(d.px.rgba); } usleep(500); }
    CHECK(no == 1 && yes == 1, "a page that isn't there: said %d times; the other came %d times", no, yes); }
  close_it();
  // handed over and asked for again, by the very same list (the app had no memory for its texture just then): made again, each time
  open_at(SITE_M, 10);
  { PgWant w; memset(&w, 0, sizeof w); w.page = 12; w.seq = seq; w.pic = 1; w.src = src_of(SITE_M); url_of(12, w.url, sizeof w.url);
    int came = 0; PgDone d;
    for (int k = 0; k < 8000 && came < 3; k++) { pg_want(&w, 1, 1); if (pg_take(&d)) { came += d.px.rgba && d.of.page == 12 && d.own == 64 + 12; free(d.px.rgba); } usleep(500); }
    CHECK(came == 3, "asked for by the same list again: it came %d times of 3", came); }
  close_it();
  // memory short: only the page shown is fetched
  flag_set(short_of_memory, 1); pg_shed();
  { const int was = asked; open_at(SITE_M, 20); CHECK(wait_for(20, 8000) >= 0, "memory short, and page 20 doesn't come"); usleep(20000); CHECK(asked - was <= 4, "memory short, and %d were fetched", asked - was); }
  flag_set(short_of_memory, 0); close_it();
  shed(); CHECK(held() == 0, "%zu bytes kept after all is let go of", held());
  // whatever comes: turned, jumped about in, closed, another one opened, on a site that breaks off, is busy; memory comes and goes
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  int turns = 0, waited = 0, longest = 0;
  size_t most = 0;
  for (unsigned round = 0; sceKernelGetProcessTimeWide() - t0 < (uint64_t)secs * 1000000; round++) {
    flag_set(breaks, round % 3 ? 30 : 0); flag_set(busy, round % 4 == 1 ? 25 : 0); flag_set(site_ms, 1 + round % 3 * 2); flag_set(site_kb, 1 + dice(8));
    open_at(dice(5), dice(PAGES));
    for (int k = 0, n = 10 + dice(60); k < n; k++, turns++) {
      const int what = dice(40);
      if (what < 24) { if (page + dir >= 0 && page + dir < PAGES) page += dir; }
      else if (what < 30) dir = -dir;
      else if (what < 34) { page = dice(PAGES); dir = 1; }
      else if (what == 34) flag_set(short_of_memory, !short_of_memory);
      else if (what == 35) pg_shed();
      else if (what < 38) memset(here, 0, sizeof here); // (their pictures are let go of: made again)
      else { if (site == SITE_S) flag_set(short_of_memory, 0); const int t = wait_for(page, 20000); // (a strip can't be cut without memory)
        CHECK(t >= 0, "round %u: page %d of site %d doesn't come: failed %d times (%d breaking off, %d busy)", round, page, site, failed[page], breaks, busy); waited++; if (t > longest) longest = t; }
      ask(); take();
      const size_t h = held();
      if (h > most) most = h;
      if (dice(3)) usleep(dice(4000));
    }
    flag_set(short_of_memory, 0);
    if (dice(2)) close_it();
  }
  flag_set(breaks, 0); flag_set(busy, 0);
  close_it();
  shed(); CHECK(held() == 0, "%zu bytes kept at the end", held());
  CHECK(most < PG_ROOM + (4u << 20), "%zu bytes of files kept at once", most);
  // (its threads go too)
  flag_set(worker_run, 0); pthread_mutex_lock(&pgmx); pthread_cond_broadcast(&pgcv); pthread_mutex_unlock(&pgmx); usleep(100000);
  for (int k = 0; k < PAGES; k++) free(pic[k]);
  free(strip);
  if (bad) { printf("pages: %d failed\n", bad); return 1; }
  printf("pages: ok (%d turned, %d waited for, %d ms at most, %d fetched, %d let go of on the way)\n", turns, waited, longest, asked, stopped);
  return 0;
}
