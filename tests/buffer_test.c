// How a video plays while it comes, on this PC: the download (src/media/stream.c) and the player's rule for when
// to play (src/media/ahead.h), both as the app has them, with made-up videos on made-up lines, a made-up player
// and made-up time: buffer_test DIR [-v] [the line's name]
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#define STEP 10000 // (us)
static uint64_t t_now;
static void tick(void);
uint64_t sceKernelGetProcessTimeWide(void) { return t_now; }
int sceKernelDelayThread(unsigned us) { for (unsigned t = 0; t < us; t += STEP) tick(); return 0; }
int sceIoPread(SceUID f, void *b, SceSize n, SceOff at) { return (int)n; } // (what's in it is no matter here)
#define fwrite(b, size, n, f) (n) // (nor is it written)
#include "../src/media/stream.c"
#undef fwrite
#include "../src/media/ahead.h"

static int bad, loud;
#define CHECK(x, ...) do { if (!(x)) { fprintf(stderr, "buffer: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); bad++; } } while (0)
static double noise(unsigned *s) { *s = *s * 1103515245u + 12345u; return (double)(*s >> 16 & 0x7FFF) / 32768; } // (0 to 1)

// ---------- videos ----------
#define PART 100 // (ms: they're made up of so much each)
typedef struct {
  const char *name;
  int secs, kbs;           // (how long it is, KB a second on average)
  int shape;               // 0: even; 1: a quiet start, then a wild part, then in between
  int last, apart;         // (its index comes after everything else; its sound comes after all its pictures)
  // (made of that)
  int n;
  int64_t *pos, *snd;      // (from where on each part is; the sound's, when it's apart)
  int64_t head, index, all; // (where its first part is; where its index is)
} Film;
static Film films[] = {
  {"clip", 8, 600, 0, 0, 0}, {"even", 90, 500, 0, 0, 0}, {"wild", 90, 500, 1, 0, 0}, {"long", 420, 250, 1, 0, 0}, {"last", 90, 500, 0, 1, 0}, {"apart", 90, 500, 0, 0, 1},
};
static void film_make(Film *f) {
  unsigned seed = 7;
  const int64_t index = 40000 + f->secs * 1200;
  double sum = 0, *w;
  f->n = f->secs * 1000 / PART;
  f->pos = malloc((size_t)(f->n + 1) * sizeof *f->pos); w = malloc((size_t)f->n * sizeof *w);
  for (int k = 0; k < f->n; k++) {
    const double x = (double)k / f->n, much = !f->shape ? 1 : x < 0.28 ? 0.5 : x < 0.5 ? 2 : 0.8;
    sum += w[k] = much * (0.75 + 0.5 * noise(&seed)) * (k % 20 ? 0.8 : 4.8); // (a key frame every two seconds)
  }
  const double pics = (double)f->secs * f->kbs * 1024 * (f->apart ? 0.96 : 1);
  int64_t p = f->head = f->last ? 48 : 48 + index;
  for (int k = 0; k < f->n; k++) { f->pos[k] = p; p += (int64_t)(w[k] / sum * pics); }
  f->pos[f->n] = p;
  if (f->apart) { f->snd = malloc((size_t)(f->n + 1) * sizeof *f->snd); for (int k = 0; k <= f->n; k++) f->snd[k] = p + (int64_t)((double)f->secs * f->kbs * 1024 * 0.04 * k / f->n); p = f->snd[f->n]; }
  f->index = f->last ? p : 24;
  f->all = f->last ? p + index : p;
  free(w);
}
static void places(const Film *f, const int64_t *pos, LvPlaces *p) {
  p->n = f->n < LV_PLACES ? f->n : LV_PLACES;
  for (int k = 0; k < p->n; k++) { const int j = (int)((int64_t)f->n * k / (p->n - 1)); p->ms[k] = j * PART; p->pos[k] = pos[j]; }
}
static void put32(uint8_t *b, int64_t n, const char *is) { for (int k = 0; k < 4; k++) { b[k] = (uint8_t)(n >> (24 - 8 * k)); b[4 + k] = (uint8_t)is[k]; } }
static const uint8_t *bytes_of(const Film *f, int64_t at) { // (its first boxes, for the download to find its index by; the rest is noughts)
  static uint8_t none[1 << 18], first[1 << 18];
  if (at) return none;
  memset(first, 0, sizeof first);
  put32(first, 24, "ftyp");
  if (f->last) put32(first + 24, f->index - 24, "mdat"); else put32(first + 24, f->head - 24, "moov");
  return first;
}

// ---------- lines ----------
// (how much comes a second, in what the video takes a second on average)
static unsigned r_seed;
static double r_fast(double t) { return 6; }
static double r_good(double t) { return 1.6; }
static double r_just(double t) { return 1.12; }
static double r_short(double t) { return 0.8; }
static double r_slow(double t) { return 0.4; }
static double r_waves(double t) { return 1.4 + sin(t * 0.4); }
static double r_holes(double t) { return fmod(t, 20) > 16 ? 0 : 2; }
static double r_falls(double t) { return t < 20 ? 2.5 : 0.8; }
static double r_rises(double t) { return t < 12 ? 0.5 : 2; }
static double r_bursts(double t) { static int at; static double v; if ((int)(t / 0.7) != at || !v) { at = (int)(t / 0.7); v = 0.05 + 2.8 * noise(&r_seed); } return v; }
static double r_shared(double t) { return 4; }
static double r_two(double t) { return 2; }
typedef struct {
  const char *name; double (*rate)(double t);
  int rtt; double each;    // (ms there and back; of one connection at most, 0: no limit)
  double mute, breaks;     // (when the first one goes silent for good; how often they break, s)
  int stops, over, jump;   // (what's asked of it: how often it may stop at most, 99: no matter; ms it may wait longer than there's no way round; ms a jump may take)
} Net;
static const Net nets[] = {
  {"fast", r_fast, 40, .over = 800, .jump = 600}, {"good", r_good, 60, .over = 1000, .jump = 1200}, {"just", r_just, 60, .stops = 1, .over = 1500, .jump = 1500},
  {"short", r_short, 60, .stops = 7, .over = 4000, .jump = 8500}, {"slow", r_slow, 60, .stops = 30, .over = 4000, .jump = 8500},
  {"waves", r_waves, 60, .over = 1000, .jump = 8500}, {"holes", r_holes, 60, .over = 1000, .jump = 1500}, {"bursts", r_bursts, 80, .over = 1500, .jump = 1500},
  {"falls", r_falls, 60, .stops = 5, .over = 4000, .jump = 7000}, {"rises", r_rises, 60, .stops = 1, .over = 11000, .jump = 1500},
  {"shared", r_shared, 60, 0.7, .over = 4000, .jump = 6000}, {"mute", r_two, 60, 0, 6, .over = 1000, .jump = 1500}, {"breaks", r_two, 60, 0, 0, 7, .over = 1000, .jump = 1500}, {"far", r_good, 500, .over = 5000, .jump = 5000},
};
typedef struct { int on, held, said, silent, fresh; int64_t from, to, at; uint64_t t0, heard; double window, owed; LvFlow f; void *tag; } Pipe;
struct LvMany { int most; };
static struct {
  const Film *f; const Net *n;
  Pipe p[4]; int idle, made, asked, muted;
  double broke; int64_t sent;
} net;
volatile int lv_net_watching;
int lv_net_online(void) { return 1; }
int lv_http_get(LvHttp *h, const char *url, uint8_t **out, size_t *n, size_t max, volatile int *c, volatile float *p, const char **e) { return -1; }
int lv_http_later(const LvHttp *h) { return 0; }
char *lv_http_why(LvHttp *h) { static char w[LV_WHY]; return w; }
void lv_http_progress_say(volatile float *p, int64_t now, int64_t total) {}
LvMany *lv_many_new(int most) { LvMany *m = malloc(sizeof *m); m->most = most; return m; }
void lv_many_free(LvMany *m) { memset(net.p, 0, sizeof net.p); free(m); }
void lv_many_set_later(LvMany *m, int on) {}
int lv_many_running(const LvMany *m) { int n = 0; for (int k = 0; k < m->most; k++) n += net.p[k].on; return n; }
int lv_many_room(const LvMany *m) { return m->most - lv_many_running(m); }
int lv_many_flow(LvMany *m, const char *url, const char *referer, int64_t from, int64_t to, const LvFlow *f, volatile int *cancel, void *tag) {
  for (int k = 0; k < m->most; k++) {
    Pipe *p = &net.p[k];
    if (p->on) continue;
    const int kept = net.idle > 0;
    if (kept) net.idle--; else net.made++;
    net.asked++;
    *p = (Pipe){.on = 1, .from = from, .at = from, .to = to ? to : net.f->all, .t0 = t_now + (uint64_t)((kept ? 1 : 3) * net.n->rtt + 30) * 1000, .window = kept ? 131072 : 32768, .f = *f, .tag = tag};
    p->heard = p->t0;
    return 1;
  }
  return 0;
}
void lv_many_stop(LvMany *m, const void *tag) { for (int k = 0; k < m->most; k++) if (net.p[k].on && net.p[k].tag == tag) net.p[k].on = 0; }
void lv_many_hold(LvMany *m, const void *tag, int on) { for (int k = 0; k < m->most; k++) if (net.p[k].on && net.p[k].tag == tag) { net.p[k].held = on; net.p[k].heard = t_now; } }
int lv_many_next(LvMany *m, int ms, LvGot *g) {
  for (int t = 0; t < ms * 1000; t += STEP) {
    tick();
    const double s = (double)t_now / 1e6, mean = (double)net.f->kbs * 1024 * STEP / 1e6;
    double left = net.n->rate(s) * mean;
    int act = 0;
    if (net.n->mute && s > net.n->mute && !net.muted) for (int k = 0; k < m->most; k++) if (net.p[k].on && net.p[k].said) { net.p[k].silent = net.muted = 1; break; }
    const int cut = net.n->breaks && s - net.broke > net.n->breaks;
    if (cut) net.broke = s;
    for (int k = 0; k < m->most; k++) act += net.p[k].on && !net.p[k].held && !net.p[k].silent && t_now >= net.p[k].t0;
    for (int k = 0; k < m->most; k++) {
      Pipe *p = &net.p[k];
      if (!p->on || p->held || t_now < p->t0) continue;
      int over = 0, st = 206, again = 0;
      if (!p->silent) {
        double v = left / act;
        if (net.n->each && v > net.n->each * mean) v = net.n->each * mean;
        if (v > p->window * STEP / 1000 / net.n->rtt) v = p->window * STEP / 1000 / net.n->rtt;
        left -= v; act--;
        p->window *= pow(2, STEP / 1000.0 / net.n->rtt); if (p->window > 4e6) p->window = 4e6;
        p->owed += v;
      }
      int64_t n = (int64_t)p->owed;
      if (n > p->to - p->at) n = p->to - p->at;
      if (n > 0) {
        p->heard = t_now;
        if (!p->said) { p->said = 1; if (!p->f.begins(p->f.u, p->from, net.f->all, 1, "")) over = 1; }
        p->owed -= (double)n;
        for (int64_t j; n > 0 && !over; n -= j) { j = n < 65536 ? n : 65536; net.sent += j; if (!p->f.comes(p->f.u, bytes_of(net.f, p->at), (size_t)j)) over = 1; p->at += j; }
      }
      if (!over && p->at >= p->to) { over = 1; net.idle++; }
      if (!over && cut) over = again = 1;
      if (!over && t_now - p->heard > (p->said ? 10000000 : 4000000)) { over = again = 1; st = -1; }
      if (over) { p->on = 0; *g = (LvGot){.tag = p->tag, .st = st, .again = again}; return 1; }
    }
  }
  return 0;
}

// ---------- the player ----------
// (as video.c goes about it: it reads some seconds ahead, waits when that runs out, and plays on when ahead.h says so)
static struct {
  const Film *f;
  LvGrow *g;
  LvPlaces pl[2];
  LvAhead a;
  int open, part, hold, again, stalls, over;
  int64_t at[2];           // (how far it has read in the file)
  int64_t index;           // (how much of its index it has read)
  double clock;            // (ms)
  uint64_t since, looked;
  int start; int64_t waited; int longest; // (what came of it: ms until it first played, ms it stood still after that)
  const int *jumps; int njumps, jumped; int64_t jump_ms; int jump_most; // (gone there, each time it has played for four seconds)
  uint64_t jump_t, plays;
} pl;
static int have(int64_t from, int64_t to) { // (read, or waited for)
  static uint8_t b[32768];
  for (int64_t p = from; p < to;) {
    const int n = to - p < (int64_t)sizeof b ? (int)(to - p) : (int)sizeof b, k = pl.g->read(pl.g, 0, p, b, n);
    if (k <= 0) { pl.g->wait(pl.g, p, 0); return 0; }
    p += k;
  }
  return 1;
}
static void look(void) {
  pl.looked = t_now;
  lv_ahead_look(&pl.a, pl.g, pl.pl, pl.f->apart, pl.at, (int64_t)pl.clock, pl.f->n * PART, 100);
  pl.a.again = pl.again;
  pl.a.waited = pl.hold ? (int)((t_now - pl.since) / 1000) : 0;
  pl.g->lead = (int)pl.a.lead; pl.g->need = pl.a.need; pl.g->spare = (int)(pl.a.spare < -1000000000 ? -1000000000 : pl.a.spare); pl.g->later = pl.a.later;
}
static void waits(int again) { pl.hold = 1; pl.since = t_now; pl.again = again; look(); }
static void tick(void) {
  t_now += STEP;
  if (!pl.f || pl.over) return;
  if (!pl.g && !(pl.g = lv_stream_of("film", NULL, 0))) return;
  if (pl.open < 3) { // (opened once a little is here, then its index read, then it takes a moment)
    if (pl.open == 0) { if (pl.g->have < 65536 || pl.g->total <= 0) return; pl.g->held = 1; pl.open = 1; pl.index = pl.f->index; }
    if (pl.open == 1) {
      const int64_t end = pl.f->last ? pl.f->all : pl.f->head;
      while (pl.index < end) { const int64_t to = pl.index + 32768 < end ? pl.index + 32768 : end; if (!have(pl.index, to)) return; pl.index = to; }
      pl.open = 2; pl.since = t_now;
      places(pl.f, pl.f->pos, &pl.pl[0]);
      if (pl.f->apart) places(pl.f, pl.f->snd, &pl.pl[1]);
      pl.at[0] = pl.f->head; if (pl.f->apart) pl.at[1] = pl.f->snd[0];
      pl.g->jump(pl.g, pl.f->head);
    }
    if (t_now - pl.since < 120000) return;
    pl.open = 3;
    waits(0);
  }
  if (pl.jumped < pl.njumps && pl.start && !pl.hold && t_now - pl.plays > 4000000) {
    const int part = pl.jumps[pl.jumped++] / PART / 20 * 20; // (its key frame)
    pl.clock = part * PART; pl.part = part;
    pl.g->jump(pl.g, -1); pl.g->jump(pl.g, pl.f->pos[part]);
    pl.at[0] = pl.f->pos[part]; if (pl.f->apart) pl.at[1] = pl.f->snd[part];
    waits(0);
    pl.jump_t = t_now;
  }
  while (pl.part < pl.f->n && pl.part * PART < pl.clock + 5000) { // (the reader)
    const int k = pl.part;
    if (!have(pl.f->pos[k], pl.f->pos[k + 1]) || (pl.f->apart && !have(pl.f->snd[k], pl.f->snd[k + 1]))) break;
    pl.at[0] = pl.f->pos[k + 1]; if (pl.f->apart) pl.at[1] = pl.f->snd[k + 1];
    pl.part++;
  }
  if (t_now - pl.looked > (pl.hold ? 40000 : 250000)) look();
  if (pl.hold) {
    const int here = pl.part == pl.f->n || pl.part * PART - pl.clock >= 200;
    if (here && (pl.g->done || lv_ahead_enough(&pl.a))) {
      const int ms = (int)((t_now - pl.since) / 1000);
      pl.hold = 0;
      pl.plays = t_now;
      if (!pl.start) pl.start = (int)(t_now / 1000);
      else if (pl.jump_t) { const int j = (int)((t_now - pl.jump_t) / 1000); pl.jump_ms += j; if (j > pl.jump_most) pl.jump_most = j; pl.jump_t = 0; }
      else { pl.waited += ms; if (ms > pl.longest) pl.longest = ms; }
    }
    return;
  }
  pl.clock += STEP / 1000.0;
  if (pl.clock >= pl.f->n * PART) { pl.over = 1; return; }
  if (pl.part < pl.f->n && pl.part * PART <= pl.clock) { pl.stalls++; waits(pl.again + 1); }
}

// ---------- one after the other ----------
typedef struct { int start, stalls, longest, jump_most, made, asked; int64_t waited, jump_ms; double twice; int st; } Came;
static Came play(Film *f, const Net *n, const int *jumps, int njumps) {
  static volatile int cancel;
  const LvWant w = {.key = "film", .file = "http://a/film.mp4", .ext = "mp4"};
  const char *err = "";
  int slot;
  lv_stream_wipe();
  t_now = 0; r_seed = 5;
  memset(&net, 0, sizeof net); memset(&pl, 0, sizeof pl);
  net.f = f; net.n = n;
  pl.f = f; pl.jumps = jumps; pl.njumps = njumps;
  Came c = {.st = lv_stream_get(NULL, &w, &cancel, NULL, &slot, &err)};
  if (c.st == 200) lv_stream_checked(slot, 1); else fprintf(stderr, "buffer: %s, %s: %d '%s'\n", f->name, n->name, c.st, err);
  for (int k = 0; k < 3600 * 100 && !pl.over && (!pl.start || pl.hold || pl.jumped < pl.njumps); k++) tick(); // (all here: it plays to its end now)
  if (pl.g) pl.g->held = 0;
  c.start = pl.start; c.stalls = pl.stalls; c.waited = pl.waited; c.longest = pl.longest; c.jump_ms = pl.jump_ms; c.jump_most = pl.jump_most;
  c.made = net.made; c.asked = net.asked; c.twice = (double)(net.sent - f->all) / (double)f->all;
  return c;
}
// (how long it would have to be waited for in all, at least, by someone who knows what the line will do: ms)
static int least(const Film *f, const Net *n) {
  double s = (3 * n->rtt + 30) / 1000.0, got = 0, late = 0;
  r_seed = 5;
  for (int k = 0; k <= f->n; k++) {
    const double want = (double)(f->pos[k] + (f->last ? f->all - f->index : 0)) + (f->apart ? (double)(f->snd[k] - f->snd[0]) : 0);
    while (got < want && s < 5000) { double v = n->rate(s); if (n->each && v > 2 * n->each) v = 2 * n->each; got += v * f->kbs * 1024 * 0.01; s += 0.01; }
    if (s - k * PART / 1000.0 > late) late = s - k * PART / 1000.0;
  }
  return (int)(late * 1000);
}

int main(int argc, char **argv) {
  const char *only = NULL;
  for (int k = 2; k < argc; k++) if (!strcmp(argv[k], "-v")) loud = 1; else only = argv[k];
  lv_stream_start(argc > 1 ? argv[1] : "/tmp");
  int cases = 0;
  for (unsigned i = 0; i < sizeof films / sizeof *films; i++) {
    Film *f = &films[i];
    film_make(f);
    for (unsigned k = 0; k < sizeof nets / sizeof *nets; k++) {
      const Net *n = &nets[k];
      if (only && strcmp(only, n->name) && strcmp(only, f->name)) continue;
      const int know = least(f, n);
      const Came c = play(f, n, NULL, 0);
      cases++;
      if (loud) printf("%-5s %-6s  plays after %5.1f s, then stands %5.1f s in %2d (at most %4.1f); knowing it all: %5.1f s; %2d connections, %3d asked, %2.0f %% twice\n", f->name, n->name, c.start / 1000.0, c.waited / 1000.0, c.stalls, c.longest / 1000.0, know / 1000.0, c.made, c.asked, c.twice * 100);
      CHECK(c.st == 200 && c.start, "%s, %s: it never played", f->name, n->name);
      if (n->each && f->apart) continue; // (it takes both connections to read it at all)
      CHECK(c.stalls <= n->stops, "%s, %s: it stopped %d times", f->name, n->name, c.stalls);
      CHECK(c.start + c.waited - know <= n->over, "%s, %s: waited for %.1f s in all, and %.1f would have done", f->name, n->name, (double)(c.start + c.waited) / 1000, know / 1000.0);
      CHECK(c.twice < 0.03 && c.asked < 60, "%s, %s: %.0f %% fetched twice, asked %d times", f->name, n->name, c.twice * 100, c.asked);
    }
  }
  // (gone here and there in as it comes)
  static const int jumps[] = {60000, 20000, 80000, 5000, 40000};
  for (unsigned k = 0; k < sizeof nets / sizeof *nets; k++) {
    if (only && strcmp(only, nets[k].name) && strcmp(only, "jumps")) continue;
    for (int i = 1; i < 6; i += 3) {
      const Came c = play(&films[i], &nets[k], jumps, 5);
      cases++;
      if (loud) printf("%-5s %-6s  five jumps: %5.2f s each, at most %5.2f; stands %5.1f s in %2d; %2d connections, %3d asked, %2.0f %% twice\n", films[i].name, nets[k].name, c.jump_ms / 5000.0, c.jump_most / 1000.0, c.waited / 1000.0, c.stalls, c.made, c.asked, c.twice * 100);
      CHECK(c.st == 200 && c.jump_ms && c.jump_most <= nets[k].jump, "%s, %s: gone somewhere else, it plays on after %.1f s", films[i].name, nets[k].name, c.jump_most / 1000.0);
      CHECK(c.twice < 0.03 && c.asked < 90, "%s, %s, gone elsewhere: %.0f %% fetched twice, asked %d times", films[i].name, nets[k].name, c.twice * 100, c.asked);
    }
  }
  for (unsigned i = 0; i < sizeof films / sizeof *films; i++) { free(films[i].pos); free(films[i].snd); }
  lv_stream_wipe();
  if (bad) printf("buffer: %d FAILED\n", bad); else printf("buffer: ok (%d videos on made-up lines)\n", cases);
  return bad != 0;
}
