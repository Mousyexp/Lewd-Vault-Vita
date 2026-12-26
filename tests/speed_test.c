// What the Wi-Fi check goes by (src/app/speed.c): how much came a moment ago, whatever the frames were like meanwhile, the
// averages kept of what's loaded, and whether the Wi-Fi Turbo plugin is among those the Vita loads. (The check itself
// goes over the network: tests/net_test.c has that part)
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#pragma GCC diagnostic ignored "-Wunused-function"
#define NO_MEMORY "no memory"
#define flag_set(x, v) ((x) = (v))
#define flag_get(x) (x)
enum { LD_VIDEO, LD_PICTURE, LD_PREVIEW, LD_LIST, LD_COMIC, LD_DOWN, LD_UP, LD_PING, LD_N };
static struct { int load_n[LD_N]; float load_ms[LD_N]; } cfg;
static uint64_t now = 5000000;
static uint64_t sceKernelGetProcessTimeWide(void) { return now; }
static volatile unsigned lv_net_in = 0xFFFFF000u, lv_net_out; // (about to go round)
static int every(unsigned n) { (void)n; return 0; }
static void cfg_save(void) {}
typedef struct { int st; } SceIoStat;
static const char *card[4][2]; // (what's on it: a name and what's in it)
static const char *card_at(const char *p) { for (int k = 0; k < 4; k++) if (card[k][0] && !strcmp(card[k][0], p)) return card[k][1]; return NULL; }
static int sceIoGetstat(const char *p, SceIoStat *st) { (void)st; return card_at(p) ? 0 : -1; }
static uint8_t *lv_read_all(const char *p, const uint8_t *key, size_t *n) { (void)key; const char *s = card_at(p); *n = s ? strlen(s) : 0; return s ? (uint8_t *)strdup(s) : NULL; }
// (the network, not asked for anything here)
typedef struct LvHttp LvHttp; typedef struct LvMany LvMany;
typedef struct { int (*begins)(void *u, int64_t at, int64_t all, int part, const char *url); int (*comes)(void *u, const uint8_t *b, size_t n); } LvFlow;
typedef struct { const char *const *headers; const uint8_t *body; size_t body_len; } LvReq;
typedef struct { int st; uint8_t *b; size_t n; char err[96]; } LvGot;
static LvHttp *lv_http_new(void) { return NULL; }
static void lv_http_free(LvHttp *h) { (void)h; }
static int lv_http_get(LvHttp *h, const char *u, uint8_t **b, size_t *n, size_t m, volatile int *c, volatile float *p, const char **e) { (void)h; (void)u; (void)b; (void)n; (void)m; (void)c; (void)p; (void)e; return -1; }
static LvMany *lv_many_new(int n) { (void)n; return NULL; }
static void lv_many_free(LvMany *m) { (void)m; }
static int lv_many_room(LvMany *m) { (void)m; return 0; }
static int lv_many_running(LvMany *m) { (void)m; return 0; }
static int lv_many_next(LvMany *m, int ms, LvGot *g) { (void)m; (void)ms; (void)g; return 0; }
static int lv_many_req(LvMany *m, const char *u, const char *r, const LvReq *q, const char *p, size_t x, volatile int *c, void *t) { (void)m; (void)u; (void)r; (void)q; (void)p; (void)x; (void)c; (void)t; return 0; }
static int lv_many_flow(LvMany *m, const char *u, const char *r, int64_t a, int64_t b, const LvFlow *f, volatile int *c, void *t) { (void)m; (void)u; (void)r; (void)a; (void)b; (void)f; (void)c; (void)t; return 0; }
#include "../src/app/speed.c"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); if (++bad > 20) exit(1); } } while (0)

// so many frames of `us` each, a megabyte a second coming and a quarter going meanwhile
static void go(int frames, int us) { for (int k = 0; k < frames; k++) { now += (unsigned)us; lv_net_in += (unsigned)us; lv_net_out += (unsigned)us / 4; tally_tick(); } }
int main(void) {
  // a megabyte a second is 8 Mbit/s, at 60 frames a second, at 20, and with one of two seconds in between
  tally_tick();
  CHECK(tally_rate(tally.ins, 0) == 0, "%f before anything came", tally_rate(tally.ins, 0));
  go(300, 16683);
  for (int a = 0; a < 40; a += 7) CHECK(fabsf(tally_rate(tally.ins, a) - 8) < 0.2f && fabsf(tally_rate(tally.outs, a) - 2) < 0.1f, "%d tenths ago: %.2f and %.2f, not 8 and 2", a, tally_rate(tally.ins, a), tally_rate(tally.outs, a));
  go(60, 50000); CHECK(fabsf(tally_rate(tally.ins, 3) - 8) < 0.4f, "at 20 frames a second: %.2f", tally_rate(tally.ins, 3));
  go(1, 2000000); for (int a = 0; a < 30; a += 3) CHECK(fabsf(tally_rate(tally.ins, a) - 8) < 0.5f, "over a long frame, %d ago: %.2f", a, tally_rate(tally.ins, a));
  // it stands still: gone after six tenths, and what was before is still there
  for (int k = 0; k < 120; k++) { now += 16683; tally_tick(); }
  CHECK(tally_rate(tally.ins, 0) == 0 && fabsf(tally_rate(tally.ins, 40) - 8) < 0.5f, "stopped: %.2f now, %.2f before", tally_rate(tally.ins, 0), tally_rate(tally.ins, 40));
  // it runs smoothly to the left: from one frame to the next what was there moves by a sixth of a tenth
  go(30, 16683); { float most = 0, was = tally_rate(tally.ins, 2); for (int k = 0; k < 30; k++) { go(1, 16683); const float v = tally_rate(tally.ins, 2); most = fmaxf(most, fabsf(v - was)); was = v; } CHECK(most < 0.6f, "a jump of %.2f", most); }
  now += 3600000000ull; tally_tick(); CHECK(tally_rate(tally.ins, 5) == 0 && tally_rate(tally.ins, 1000) == 0, "after an hour's sleep: %.2f", tally_rate(tally.ins, 5));
  // a clock that's gone back, by a tenth, by five seconds, to before it began: no end to it once, now begun anew
  for (int k = 0; k < 3; k++) { now -= k == 0 ? 100000 : k == 1 ? 5000000 : now - 1000; for (int j = 0; j < 3; j++) tally_tick(); CHECK(tally_rate(tally.ins, 0) == 0, "gone back: %.2f", tally_rate(tally.ins, 0)); go(120, 16683); CHECK(fabsf(tally_rate(tally.ins, 2) - 8) < 0.2f, "and after: %.2f", tally_rate(tally.ins, 2)); }
  now += 200000000;
  // averages: the first as it is, later ones by about a thirtieth; one that took two minutes says nothing
  load_took(LD_VIDEO, now - 2000000); CHECK(cfg.load_ms[LD_VIDEO] == 2000 && cfg.load_n[LD_VIDEO] == 1, "%f", cfg.load_ms[LD_VIDEO]);
  load_took(LD_VIDEO, now - 1000000); CHECK(fabsf(cfg.load_ms[LD_VIDEO] - 1500) < 0.1f, "%f", cfg.load_ms[LD_VIDEO]);
  load_took(LD_VIDEO, now - 130000000); CHECK(cfg.load_n[LD_VIDEO] == 2, "%d", cfg.load_n[LD_VIDEO]);
  for (int k = 0; k < 200; k++) load_took(LD_VIDEO, now - 500000);
  CHECK(fabsf(cfg.load_ms[LD_VIDEO] - 500) < 5, "after 200 of half a second: %f", cfg.load_ms[LD_VIDEO]);
  // the plugin: listed, listed behind a #, a file that isn't listed, in the list that isn't the one used
  #define PLUGS(a, b, c, d, want) do { memset(card, 0, sizeof card); card[0][0] = a; card[0][1] = b; card[1][0] = c; card[1][1] = d; const int g_ = turbo_look(); CHECK(g_ == want, "\"%s\": %d, not %d", b ? b : "", g_, want); } while (0)
  static const char U[] = "ur0:tai/config.txt", X[] = "ux0:tai/config.txt";
  PLUGS(NULL, NULL, NULL, NULL, TURBO_NONE);
  PLUGS(U, "*KERNEL\nur0:tai/henkaku.skprx\n", NULL, NULL, TURBO_NONE);
  PLUGS(U, "*KERNEL\nur0:tai/wifiturbo_kernel.skprx\n*main\nur0:tai/wifiturbo.suprx", NULL, NULL, TURBO_ON);
  PLUGS(U, "*KERNEL\r\n \tur0:tai/WiFiTurbo_kernel.skprx\r\n", NULL, NULL, TURBO_ON);
  PLUGS(U, "#ur0:tai/wifiturbo_kernel.skprx\n  # ur0:tai/wifiturbo.suprx\n", NULL, NULL, TURBO_OFF);
  PLUGS(U, "#ur0:tai/wifiturbo_kernel.skprx\nur0:tai/wifiturbo.suprx\n", NULL, NULL, TURBO_ON);
  PLUGS(U, "*KERNEL\nur0:tai/wifiturbo_kernel.skprx\n", X, "*KERNEL\n", TURBO_OFF);
  PLUGS(U, "", X, "ur0:tai/wifiturbo_kernel.skprx", TURBO_ON);
  PLUGS(U, "wifiturb", "ur0:tai/wifiturbo.suprx", "x", TURBO_OFF);
  PLUGS(U, "", NULL, NULL, TURBO_NONE);
  if (!bad) printf("speed: ok\n");
  return bad != 0;
}
