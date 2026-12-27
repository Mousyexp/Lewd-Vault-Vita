// How quick the Wi-Fi is: what comes and goes just now (the tally), how long what's loaded over it takes on
// average (load_took), a check of the connection on a thread of its own (spd: how soon it's answered, then down,
// then up), and whether the Wi-Fi Turbo plugin is there. The window that shows it: screens/wifi_check.c.
// Compiled inside main.c.

// ----- what has come and gone by each tenth of a second (the drawing thread's; core/net.c counts it) -----
enum { TALLY = 256, TALLY_OVER = 6 };
#define TALLY_US 100000
static struct { uint64_t t0; float part; unsigned k, in, out, ins[TALLY], outs[TALLY]; } tally; // (k: the last whole tenth; part: how much of the next has gone)
static volatile int loads_new; // (the averages below have moved since they were written)
static void tally_tick(void) { // (every frame)
  const uint64_t t = sceKernelGetProcessTimeWide();
  const unsigned a = lv_net_in, b = lv_net_out;
  if (!tally.t0) {
    tally.t0 = t; tally.k = TALLY; tally.in = a; tally.out = b;
    for (int j = 0; j < TALLY; j++) { tally.ins[j] = a; tally.outs[j] = b; }
  }
  const unsigned k = TALLY + (unsigned)((t - tally.t0) / TALLY_US);
  const int d = (int)(k - tally.k);
  if (t < tally.t0 || d < 0) { tally.t0 = 0; return; } // (a clock gone back: begun anew)
  tally.part = (float)((t - tally.t0) % TALLY_US) / TALLY_US;
  for (int j = d > TALLY ? d - TALLY + 1 : 1; j <= d; j++) { // (a slow frame: spread over the tenths it took)
    const float f = (float)j / d;
    tally.ins[(tally.k + j) % TALLY] = tally.in + (unsigned)((float)(a - tally.in) * f);
    tally.outs[(tally.k + j) % TALLY] = tally.out + (unsigned)((float)(b - tally.out) * f);
  }
  if (d) { tally.k = k; tally.in = a; tally.out = b; }
  if (flag_get(loads_new) && every(60 * 60 * 10)) cfg_save();
}
// How fast it was that many tenths of a second ago, over the six before that: Mbit/s (of: tally.ins or outs)
static float tally_rate(const unsigned *of, float ago) {
  ago += 1 - tally.part;
  const unsigned back = (unsigned)ago + 1, i = tally.k - back;
  if (back + TALLY_OVER >= TALLY) return 0;
  const float f = back - ago;
  const unsigned p = of[i % TALLY] - of[(i - TALLY_OVER) % TALLY], q = of[(i + 1) % TALLY] - of[(i + 1 - TALLY_OVER) % TALLY];
  return ((float)p * (1 - f) + (float)q * f) * 8 / (TALLY_OVER * TALLY_US);
}

// ----- how long things take to load: an average of about the last thirty of each, kept with the settings -----
static pthread_mutex_t ld_mx = PTHREAD_MUTEX_INITIALIZER;
static void load_avg(int kind, float v) { // (any thread; ms, and a check's Mbit/s)
  pthread_mutex_lock(&ld_mx);
  const int n = cfg.load_n[kind] < 30 ? cfg.load_n[kind] + 1 : 30;
  cfg.load_ms[kind] += (v - cfg.load_ms[kind]) / n;
  if (cfg.load_n[kind] < 99999) cfg.load_n[kind]++;
  pthread_mutex_unlock(&ld_mx);
  flag_set(loads_new, 1);
}
static int load_of(int kind, float *ms) { // (how many there were, and their average)
  pthread_mutex_lock(&ld_mx);
  const int n = cfg.load_n[kind];
  *ms = cfg.load_ms[kind];
  pthread_mutex_unlock(&ld_mx);
  return n;
}
static int loads_moved(void) { return __atomic_exchange_n(&loads_new, 0, __ATOMIC_ACQ_REL); } // (since it was asked last)
static void load_took(int kind, uint64_t since) { // (since: when it was asked for)
  const uint64_t us = sceKernelGetProcessTimeWide() - since;
  if (us < 120000000) load_avg(kind, us / 1000.0f); // (longer: the Vita slept meanwhile, or the Wi-Fi was gone)
}

// ----- the Wi-Fi Turbo plugin: is it in the list of plugins the Vita loads? -----
enum { TURBO_ASK, TURBO_NONE, TURBO_OFF, TURBO_ON };
static volatile int turbo;
// (its lines there: 0 none, 1 they're all behind a #, which switches them off, 2 there are some that count)
static int turbo_in(const char *s) {
  int found = 0;
  while (s && *s) {
    const char *end = s + strcspn(s, "\r\n");
    while (s < end && (*s == ' ' || *s == '\t')) s++;
    const int off = *s == '#';
    for (; end - s >= 9; s++) if (!strncasecmp(s, "wifiturbo", 9)) { if (!off) return 2; found = 1; break; }
    s = end + (*end != 0);
  }
  return found;
}
static int turbo_look(void) {
  // (the memory card's list is the one that counts when there is one; the Vita's own else)
  static const char *const LISTS[] = {"ux0:tai/config.txt", "ur0:tai/config.txt"};
  static const char *const FILES[] = {"ur0:tai/wifiturbo_kernel.skprx", "ux0:tai/wifiturbo_kernel.skprx", "ur0:tai/wifiturbo.suprx", "ux0:tai/wifiturbo.suprx"};
  int seen = 0, lists = 0;
  for (int k = 0; k < 2; k++) {
    size_t n = 0;
    char *b = (char *)lv_read_all(LISTS[k], NULL, &n);
    if (!b) continue;
    const int in_ = turbo_in(b);
    free(b);
    if (!lists++ && in_ == 2) return TURBO_ON;
    seen |= in_;
  }
  SceIoStat st;
  for (int k = 0; k < 4 && !seen; k++) seen = sceIoGetstat(FILES[k], &st) >= 0;
  return seen ? TURBO_OFF : TURBO_NONE;
}

// ----- the check -----
enum { SPD_NONE, SPD_ASK, SPD_DOWN, SPD_UP, SPD_DONE, SPD_FAILED };
enum { SPD_LINES = 3, SPD_BODY = 1024 * 1024 };
static struct {
  volatile int stage, stop, there;                       // (there: its thread is)
  volatile float part, ping, down, up, down_top, up_top; // (how far this stage is; ms; Mbit/s, over all of it and its best second)
  char why[96];
} spd;
static const char *spd_site = "https://speed.cloudflare.com"; // (the tests have their own)
static int spd_begins(void *u, int64_t at, int64_t all, int part, const char *url) { (void)u; (void)at; (void)all; (void)part; (void)url; return 1; }
static int spd_comes(void *u, const uint8_t *b, size_t n) { (void)u; (void)b; (void)n; return !spd.stop; } // (nothing of it is kept)
// How soon it's answered: the middle of six, after one that makes the connection
static int spd_ask(void) {
  LvHttp *h = lv_http_new();
  char url[160];
  float took[6];
  int n = 0, st = -1;
  const char *err = NULL;
  snprintf(url, sizeof url, "%s/__down?bytes=0", spd_site);
  for (int k = 0; h && k < 7 && !spd.stop; k++) {
    uint8_t *b = NULL; size_t got = 0;
    const uint64_t t = sceKernelGetProcessTimeWide();
    st = lv_http_get(h, url, &b, &got, 4096, &spd.stop, NULL, &err);
    const float ms = (sceKernelGetProcessTimeWide() - t) / 1000.0f;
    free(b);
    if (st != 200) break;
    if (k) { int j = n++; while (j > 0 && took[j - 1] > ms) { took[j] = took[j - 1]; j--; } took[j] = ms; }
    spd.part = (k + 1) / 7.0f;
  }
  if (st != 200) snprintf(spd.why, sizeof spd.why, "%s", !h ? NO_MEMORY : err && err[0] ? err : "No answer");
  if (h) lv_http_free(h);
  if (n) spd.ping = took[n / 2];
  return n > 0;
}
// One way, over three connections: what gets through from second `from` on until second `to`
static int spd_way(int up, const uint8_t *body, float from, float to, volatile float *all, volatile float *top) {
  static const LvFlow NOTHING = {.begins = spd_begins, .comes = spd_comes};
  static const char *const KIND[] = {"Content-Type: application/octet-stream", NULL};
  const LvReq rq = {.headers = KIND, .body = body, .body_len = SPD_BODY};
  char url[160];
  snprintf(url, sizeof url, up ? "%s/__up" : "%s/__down?bytes=25000000", spd_site);
  LvMany *m = lv_many_new(SPD_LINES);
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  unsigned had[11] = {0}, base = 0, through = 0; // (through: what was sent and answered for)
  int bad = 0, tenth = 0, over = 0;
  float began = 0, last = 0;
  while (m && !spd.stop && !over) {
    while (bad < 4 && lv_many_room(m) > 0 && (up ? lv_many_req(m, url, NULL, &rq, NULL, 4096, &spd.stop, NULL) : lv_many_flow(m, url, NULL, 0, 0, &NOTHING, &spd.stop, NULL))) {}
    LvGot g;
    if (lv_many_next(m, 40, &g)) {
      if (g.st < 200 || g.st >= 300) { bad++; snprintf(spd.why, sizeof spd.why, "%s", g.err[0] ? g.err : "No answer"); }
      else if (up) { through += SPD_BODY; last = (sceKernelGetProcessTimeWide() - t0) / 1e6f; }
      free(g.b);
    }
    const float t = (sceKernelGetProcessTimeWide() - t0) / 1e6f;
    const unsigned now_ = up ? lv_net_out : lv_net_in;
    if (!tenth) for (int k = 0; k < 11; k++) had[k] = now_;
    if (t >= from && !began) { began = t; base = now_; }
    if (began && t > began + 0.4f) *all = (float)(now_ - base) * 8 / ((t - began) * 1e6f);
    for (; tenth <= (int)(t * 10); tenth++) had[tenth % 11] = now_;
    if (t >= 1 && began) { const float best = (float)(now_ - had[tenth % 11]) * 8 / 1e6f; if (best > *top) *top = best; }
    spd.part = fminf(1, t / to);
    over = t >= to || (bad >= 4 && !lv_many_running(m));
  }
  if (!m) snprintf(spd.why, sizeof spd.why, NO_MEMORY);
  if (m) lv_many_free(m);
  if (last > 0) *all = fmaxf(*all, through * 8 / (last * 1e6f)); // (it had been taken in at once, on its way only later)
  if (*top < *all) *top = *all;
  if (*all > 0.005f) return 1;
  if (!spd.why[0]) snprintf(spd.why, sizeof spd.why, "hardly anything got through");
  return 0;
}
static void *spd_main(void *arg) {
  (void)arg;
  uint8_t *body = NULL;
  int ok = spd_ask();
  if (ok && !spd.stop) { spd.part = 0; flag_set(spd.stage, SPD_DOWN); ok = spd_way(0, NULL, 1, 5.5f, &spd.down, &spd.down_top); }
  if (ok && !spd.stop) {
    ok = (body = calloc(1, SPD_BODY)) != NULL;
    if (!ok) snprintf(spd.why, sizeof spd.why, NO_MEMORY);
    else { spd.part = 0; flag_set(spd.stage, SPD_UP); ok = spd_way(1, body, 0.8f, 4.8f, &spd.up, &spd.up_top); }
  }
  free(body);
  if (spd.ping > 0) load_avg(LD_PING, spd.ping);
  if (ok && !spd.stop) { load_avg(LD_DOWN, spd.down); load_avg(LD_UP, spd.up); }
  flag_set(spd.stage, spd.stop ? SPD_NONE : ok ? SPD_DONE : SPD_FAILED);
  flag_set(spd.there, 0);
  return NULL;
}
static int spd_start(void) { // (0: the last one's still on its way out, or there's no thread to be had: later)
  if (flag_get(spd.there)) return 0;
  spd.stop = 0; spd.part = spd.ping = spd.down = spd.up = spd.down_top = spd.up_top = 0; spd.why[0] = 0;
  spd.there = 1; flag_set(spd.stage, SPD_ASK);
  pthread_t t; pthread_attr_t at;
  pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024);
  const int made = pthread_create(&t, &at, spd_main, NULL) == 0;
  pthread_attr_destroy(&at);
  if (made) pthread_detach(t); else { spd.there = 0; spd.stage = SPD_NONE; }
  return made;
}
