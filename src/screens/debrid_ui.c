// Debrid: torrents, by an account at TorBox, Real-Debrid, AllDebrid, Premiumize or Debrid-Link (core/debrid.c does the work). It takes
// an API key of that account: till there's one the source is off, locked, and nothing of it is asked for; nor with a key the service
// turns down. Here: each service's key, what it says of it, what's wanted of the torrents, and the window for all of that.
// (part of main.c's one translation unit: #included there, in order; see main.c)
enum { DK_NONE, DK_ASKING, DK_UNTOLD, DK_GOOD, DK_REFUSED, DK_UNPAID }; // (untold: the service couldn't be asked yet: it's used, and asked again)
static struct { int st, busy, gen, told, read; long long until; char plan[24]; unsigned next; } dk; // (told: it was asked for, so it's said; gen: the key it's about)
static struct { volatile int done; int gen, r; LvDebridAcct a; char why[LV_WHY]; } dk_got; // (the thread's answer)
typedef struct { int gen; char key[LV_WHY]; } DkJob;
// The keys, one for each service (ux0:data/LWDV00001/debrid_keys.txt: "<its tag>\t<the key>" a line). The chosen one's is what everything
// else goes by: it's with the Browser's keys, as the site's, its service before it ("ad:<key>")
#define DK_KEY 96
static char dkeys[DB_N][DK_KEY];
static struct { int st; long long until; char plan[24]; } dk_was[DB_N]; // (what each said last, while the app runs: for its card)
static int dk_changed; // (something of what's wanted is another now: what was found is looked for again once the window's shut)

static int debrid_chosen(void) { return cfg.dsvc > DB_NONE && cfg.dsvc < DB_N ? cfg.dsvc : DB_TORBOX; }
static const char *dk_bare(const char *k) { return strchr(k, ':') ? strchr(k, ':') + 1 : k; }
static void debrid_wishes(void) { // (what the list of torrents is put in order by: core/booru.c)
  if (cfg.dno == LV_TQ_ALL) cfg.dno = 0;
  lv_torrent_wish(&(LvTorrentWish){.sort = cfg.dsort, .no = cfg.dno, .most_mb = cfg.dmost, .heavy = cfg.dheavy, .uncut = cfg.duncut, .lang = cfg.dlang});
}
static int dk_put(void) { // (the chosen one's where the others look for it. 1: it's another than was there)
  const int site = debrid_site(), svc = debrid_chosen();
  char k[sizeof wkeys[0]] = "";
  if (site < 0) return 0;
  if (dkeys[svc][0]) snprintf(k, sizeof k, "%s:%s", lv_debrid_tag(svc), dkeys[svc]);
  if (!strcmp(k, wkeys[site])) return 0;
  pthread_mutex_lock(&wmx);
  snprintf(wkeys[site], sizeof wkeys[site], "%s", k);
  pthread_mutex_unlock(&wmx);
  memset(k, 0, sizeof k);
  return 1;
}
static void dk_files(void) { // (all that's in the files, from memory: once)
  static int done;
  if (done) return;
  done = 1;
  char ln[300];
  int some = 0;
  Lines f = kept_lines(DATA "/debrid_keys.txt");
  while (line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t');
    if (!t) continue;
    *t++ = 0;
    for (int d = 1; d < DB_N; d++) if (!strcmp(ln, lv_debrid_tag(d)) && lv_debrid_fits(d, t)) { snprintf(dkeys[d], DK_KEY, "%s", t); some = 1; }
  }
  lines_end(&f);
  if (!some) { // (from a version with one key and no more: it's with the Browser's)
    f = kept_lines(DATA "/web_keys.txt");
    while (line_next(&f, ln, sizeof ln)) {
      ln[strcspn(ln, "\r\n")] = 0;
      const int d = !strncmp(ln, "Debrid\t", 7) ? lv_debrid_svc(ln + 7) : DB_NONE;
      if (d) { snprintf(dkeys[d], DK_KEY, "%s", dk_bare(ln + 7)); if (!cfg.dsvc) cfg.dsvc = d; }
    }
    lines_end(&f);
  }
  memset(ln, 0, sizeof ln);
}
static void dk_read(void) {
  dk.read = 1;
  web_start(); wlists_load(); // (the keys of the Browser's sites, your own too)
  dk_files();
  dk_put();
}
static const char *dk_key(void) {
  const int s = debrid_site();
  if (!dk.read) dk_read();
  return s >= 0 ? wkeys[s] : "";
}
static void dk_save(void) {
  MemF f = {0};
  for (int d = 1; d < DB_N; d++) if (dkeys[d][0]) mf_printf(&f, "%s\t%s\n", lv_debrid_tag(d), dkeys[d]);
  file_save(DATA "/debrid_keys.txt", &f);
  wkeys_save();
}
static int debrid_usable(void) { return dk_key()[0] && dk.st != DK_REFUSED && dk.st != DK_UNPAID; }
static const char *debrid_service(void) { dk_key(); return lv_debrid_name(debrid_chosen()); }

static void *dk_main(void *arg) {
  DkJob *j = arg;
  const char *err = NULL;
  LvHttp *h = lv_http_new();
  memset(&dk_got.a, 0, sizeof dk_got.a);
  dk_got.r = h ? lv_debrid_account(h, j->key, &dk_got.a, NULL, &err) : -1;
  snprintf(dk_got.why, sizeof dk_got.why, "%s", err ? err : "No answer");
  dk_got.gen = j->gen;
  if (h) lv_http_free(h);
  memset(j, 0, sizeof *j);
  free(j);
  flag_set(dk_got.done, 1);
  return NULL;
}
static void debrid_check(int told) {
  if (told) dk.told = 1;
  if (dk.busy || !dk_key()[0]) return;
  DkJob *j = calloc(1, sizeof *j);
  if (!j) return;
  j->gen = dk.gen;
  snprintf(j->key, sizeof j->key, "%s", dk_key());
  dk.busy = 1; dk_got.done = 0; dk_again = 0;
  if (dk.st < DK_GOOD) dk.st = DK_ASKING;
  if (!aside(dk_main, j, 256)) { memset(j, 0, sizeof *j); free(j); dk.busy = 0; dk.st = DK_UNTOLD; }
}
// Each frame: what the service said, taken; look: it's a page that shows it, so it's asked, once each time the app runs
static void debrid_step(int look) {
  static int wished;
  if (!wished) { wished = 1; debrid_wishes(); }
  if (dk_changed && !debrid_shown()) { dk_changed = 0; debrid_wishes(); ep_debrid_anew(); }
  if (dk.busy && flag_get(dk_got.done)) {
    char l[120];
    const int was = debrid_usable(), told = dk.told;
    dk.busy = 0;
    if (dk_got.gen != dk.gen) { if (dk_key()[0]) debrid_check(told); return; } // (another key since)
    dk.told = 0;
    dk.next = now_at() + 60 * 60;
    if (dk_got.r == 0) {
      dk.st = dk_got.a.state == DA_GOOD ? DK_GOOD : dk_got.a.state == DA_UNPAID ? DK_UNPAID : DK_REFUSED;
      dk.until = dk_got.a.until;
      snprintf(dk.plan, sizeof dk.plan, "%s", dk_got.a.plan);
      dk_was[debrid_chosen()].st = dk.st; dk_was[debrid_chosen()].until = dk.until; snprintf(dk_was[debrid_chosen()].plan, sizeof dk_was[0].plan, "%s", dk.plan);
    } else if (dk.st < DK_GOOD) dk.st = DK_UNTOLD;
    const int now = debrid_usable();
    if (now != was) ep_debrid_anew();
    if (told || (was && !now)) {
      if (dk_got.r) snprintf(l, sizeof l, "%s", dk_got.why);
      else if (dk.st == DK_GOOD) snprintf(l, sizeof l, "%s took your key: Debrid is on", debrid_service());
      else snprintf(l, sizeof l, dk.st == DK_REFUSED ? "%s didn't take your key: Debrid stays off" : "That %s account has no paid plan: Debrid stays off", debrid_service());
      sfx(!dk_got.r && now ? SFX_DONE : SFX_ERROR);
      say(l);
    }
  }
  if (!look || dk.busy) return;
  if (!dk_key()[0]) { dk.st = DK_NONE; return; }
  if (dk.st == DK_NONE) { dk.st = DK_UNTOLD; dk.next = 0; }
  if ((dk.st == DK_UNTOLD || flag_get(dk_again)) && (!dk.next || (int)(now_at() - dk.next) >= 0) && online_now()) debrid_check(0);
}
static void dk_other(void) { // (it's about another key now, or none: what was said of the last one goes for it no more)
  const int svc = debrid_chosen(), has = dkeys[svc][0] != 0;
  dk.gen++; dk.next = 0; dk.st = !has ? DK_NONE : dk_was[svc].st >= DK_GOOD ? dk_was[svc].st : DK_UNTOLD;
  dk.until = dk_was[svc].until; snprintf(dk.plan, sizeof dk.plan, "%s", dk_was[svc].plan);
  ep_debrid_anew();
}
static void debrid_choose(int svc) { // (whose account from now on)
  dk_key();
  if (svc <= DB_NONE || svc >= DB_N || svc == debrid_chosen()) return;
  cfg.dsvc = svc;
  if (dk_put()) dk_save(); // (all of them: the one chosen till now may be from a version that kept it with the Browser's alone)
  cfg_save();
  dk_other();
}
static void debrid_key_ask(void) {
  char t[64];
  if (ime_open) return;
  dk_key();
  sfx(SFX_OPEN);
  snprintf(t, sizeof t, dkeys[debrid_chosen()][0] ? "The new %s API key" : "Your %s API key", debrid_service());
  ime_start(26, t, "", 0);
}
// An account's key, typed in or sent from a phone ("ad:<key>": whose it is said too); none: the chosen one's is taken out
static void debrid_key_set(const char *got) {
  char key[DK_KEY]; size_t n = 0;
  dk_key(); // (the others are read before they're all written again)
  int svc = debrid_chosen();
  for (int d = 1; d < DB_N; d++) if (!strncmp(got, lv_debrid_tag(d), 2) && got[2] == ':') { svc = d; got += 3; break; }
  for (; *got && n + 1 < sizeof key; got++) if (isalnum((unsigned char)*got) || strchr("-_.", *got)) key[n++] = *got;
  key[n] = 0;
  if (debrid_site() < 0 || (!n && !dkeys[svc][0])) return;
  if (n && !lv_debrid_fits(svc, key)) { // (another one's, by its shape: that's the one it's for)
    const int is = lv_debrid_svc(key);
    char l[120];
    if (!is) { snprintf(l, sizeof l, "That isn't the shape of a %s key: a letter may be missing", lv_debrid_name(svc)); sfx_nope(); say(l); return; }
    svc = is;
  }
  if (n) cfg.dsvc = svc;
  snprintf(dkeys[svc], DK_KEY, "%s", key);
  memset(&dk_was[svc], 0, sizeof dk_was[0]);
  dk_put(); dk_save(); cfg_save();
  memset(key, 0, sizeof key);
  if (n) ep_debrid_on();
  dk_other();
  if (!n) { sfx(SFX_CLOSE); say(svc == debrid_chosen() ? "The key was removed: Debrid is off" : "The key was removed"); }
  else if (!lv_net_online()) { sfx(SFX_DONE); say("Key saved. It's checked once there's Wi-Fi"); }
  else { sfx(SFX_DONE); debrid_check(1); }
}

// ---------- how it's said, wherever the source is listed ----------
#define DK_AMBER RGBA(255, 190, 70, 255)
#define DK_RED RGBA(255, 92, 92, 255)
#define DK_GREEN RGBA(90, 214, 120, 255)
static const char *debrid_label(unsigned *col) { // (in capitals: it isn't used, and why. NULL: it is)
  if (!dk_key()[0]) { *col = DK_AMBER; return "API KEY NEEDED"; }
  if (dk.st == DK_REFUSED) { *col = DK_RED; return "KEY REFUSED"; }
  if (dk.st == DK_UNPAID) { *col = DK_RED; return "NO PAID PLAN"; }
  return NULL;
}
// ("Pro · 65 days left")
static void debrid_plan(char *o, size_t cap) {
  const int days = dk.until ? lv_debrid_days(dk.until, (long long)time(NULL)) : -1;
  size_t n = (size_t)snprintf(o, cap, "%s", dk.st == DK_GOOD ? dk.plan : "");
  if (dk.st == DK_GOOD && days >= 0 && n < cap) snprintf(o + n, cap - n, days == 1 ? "%s%d day left" : "%s%d days left", n ? " \u00b7 " : "", days);
}
// (one line for the Wi-Fi screen it's sent through)
static void debrid_told(char *o, size_t cap, unsigned *col) {
  char plan[80];
  debrid_plan(plan, sizeof plan);
  *col = !dk_key()[0] ? DK_AMBER : dk.st == DK_REFUSED || dk.st == DK_UNPAID ? DK_RED : dk.st == DK_GOOD ? DK_GREEN : TEXT;
  if (!dk_key()[0]) snprintf(o, cap, "No key here yet: Debrid is off");
  else if (dk.busy) snprintf(o, cap, "Asking %s about the key\u2026", debrid_service());
  else if (dk.st == DK_REFUSED) snprintf(o, cap, "%s doesn't take this key: Debrid is off", debrid_service());
  else if (dk.st == DK_UNPAID) snprintf(o, cap, "That %s account has no paid plan: Debrid is off", debrid_service());
  else if (dk.st == DK_GOOD) snprintf(o, cap, "Debrid is on: %s%s%s", debrid_service(), plan[0] ? "  \u00b7  " : "", plan);
  else snprintf(o, cap, "The key is saved. %s hasn't been asked yet", debrid_service());
}
// (and for its row in Settings, the files alone being looked at)
static const char *debrid_row(void) {
  static char l[64];
  unsigned c;
  if (!flag_get(kept_all)) return "";
  dk_files();
  if (!dkeys[debrid_chosen()][0]) return "Add your key";
  if (dk.read && dk.st != DK_GOOD && debrid_label(&c)) return dk.st == DK_REFUSED ? "Key refused" : "No paid plan";
  snprintf(l, sizeof l, "%s", lv_debrid_name(debrid_chosen()));
  return l;
}
static int debrid_row_on(void) { return dkeys[debrid_chosen()][0] && dk.st != DK_REFUSED && dk.st != DK_UNPAID; }
// The label: a key, and the words, dark on its colour, a light going over it now and then. Its width
static float key_label(float x, float y, const char *l, unsigned col) {
  const float w = title_w(12, l) + 36;
  rrect_round(x, y, w, 24, 12, col);
  if (!eco_on) sheen(x, y, w, 24, 12, 0, 0.7f, 60);
  icon_sc("key", x + 16, y + 12, 0.6f, RGBA(24, 14, 6, 255));
  bold(x + 28, y + 17, RGBA(24, 14, 6, 255), 12, l, (int)w);
  return w;
}
static float key_label_w(const char *l) { return title_w(12, l) + 36; }

// ---------- its window ----------
// A window's button (kind, k: its own; on: the arrows are on it)
static int key_btn(int kind, int k, int on, float x, float y, float w, float h, const char *ic, const char *l, int main_, unsigned col, float in_) {
  GROUP(0, 14 * (1 - in_), sink(key_of(99, kind * 8 + k, 1), touch_on(x, y, w, h)), x + w / 2, y + h / 2, in_);
  rrect(x, y, w, h, 14, main_ ? RGBA(255, 255, 255, 255) : RGBA(255, 255, 255, 34));
  const int tw = text_w(16, l) + 26;
  icon_sc(ic, x + (w - tw) / 2 + 9, y + h / 2, 0.72f, col); text(x + (w - tw) / 2 + 26, y + h / 2 + 6, col, 16, l);
  if (on && !touch_mode) focus_ring_box(x, y, w, h, 14);
  return win_up > 0.5f && hit((int)x, (int)y, (int)w, (int)h);
}
static void debrid_phone(void) {
  if (!loaded_vault) { sfx_nope(); say("Open your vault first"); return; } // (what comes from the page is taken with it)
  sfx(SFX_OPEN); wf_return = screen; wf_last[0] = 0; wf_debrid = 1; screen = S_WIFI;
}
// On its left the five services, on its right the chosen one's account and what's wanted of the torrents, a list that scrolls
enum { IT_SVC = 1, IT_KEY, IT_SORT, IT_QUAL, IT_MOST, IT_LANG, IT_UNCUT, IT_HEAVY, IT_ONLY, IT_WAIT, IT_RESET, IT_USE };
enum { B_TYPE, B_PHONE, B_CHECK, B_OUT };
typedef struct { signed char kind; short val; float x, y, w, h; const char *l; } DwItem; // (y: in the list; w: worked out once)
static struct { int on, sel, sure, n, laid, groups, follow; unsigned sure_at; float high, scroll, v; Spring go; int back; DwItem it[72]; struct { float y; const char *l, *say; } g[10]; } dw;
#define DW_X 24
#define DW_Y 16
#define DW_W (W - 48)
#define DW_H (H - 32)
#define DW_LW 268  // (the services' cards)
#define DW_TOP 66  // (under the title)
#define DW_ROOM (DW_H - DW_TOP - 40)
#define DW_CARD 78
static const struct { const char *l; int v; } DW_MOST[] = {{"Any size", 0}, {"300 MB", 300}, {"500 MB", 500}, {"1 GB", 1024}, {"2 GB", 2048}, {"4 GB", 4096}},
  DW_WAIT[] = {{"As long as it gets on", 0}, {"1 minute", 60}, {"3 minutes", 180}, {"10 minutes", 600}}, DW_QUAL[] = {{"4K", LV_TQ_4K}, {"1080p", LV_TQ_1080}, {"720p", LV_TQ_720}, {"480p", LV_TQ_480}, {"Not said", LV_TQ_UNSAID}};
static const char *const DW_SORT[LV_TS_N] = {[LV_TS_VITA] = "Best for the Vita", [LV_TS_QUALITY] = "Quality, then seeders", [LV_TS_QSIZE] = "Quality, then size", [LV_TS_SEEDS] = "Most seeders", [LV_TS_SIZE] = "Largest", [LV_TS_SMALL] = "Smallest"},
  *const DW_UNCUT[] = {"Either", "Uncensored first", "Uncensored only"}, *const DW_HEAVY[] = {"Last", "Never", "As any other"};
static int debrid_shown(void) { return dw.on; }
static void debrid_open(void) { memset(&dw, 0, sizeof dw); dw.on = 1; dw.follow = 1; dw.laid = -1; dk.next = 0; dk_key(); sfx(SFX_OPEN); }
static void dw_add(int kind, int val, const char *l, float x, float y, float w, float h) { if (dw.n < COUNT(dw.it)) dw.it[dw.n++] = (DwItem){(signed char)kind, (short)val, x, y, w, h, l}; }
// (where everything is: once, and again when there's a key or none any more)
static void dw_lay(int has) {
  const float rw = DW_W - DW_LW - 62;
  float y = 0, x;
  dw.laid = has; dw.n = dw.groups = 0;
  for (int d = 1; d < DB_N; d++) dw_add(IT_SVC, d, lv_debrid_name(d), 0, (d - 1) * (DW_CARD + 4.0f), DW_LW, DW_CARD - 4);
  { static const char *const L[2][4] = {{"Enter the key", "From a phone"}, {"New key", "From a phone", "Check", "Remove"}}; static const float P[2][4] = {{0.5f, 0.5f}, {0.25f, 0.31f, 0.21f, 0.23f}};
    const int n = has ? 4 : 2; const float all = rw - 32 - 8 * (n - 1);
    x = 16; for (int k = 0; k < n; k++) { dw_add(IT_KEY, k, L[has][k], x, 100, all * P[has][k], 44); x += all * P[has][k] + 8; } }
  y = 160 + 16;
  if (has) { dw_add(IT_USE, 0, "Use Debrid for episodes", 0, y, rw, 62); y += 62 + 22; }
#define DW_GROUP(l_, say_) do { dw.g[dw.groups].y = y; dw.g[dw.groups].l = l_; dw.g[dw.groups++].say = say_; y += 52; x = 0; } while (0)
#define DW_PILL(kind, v, l_) do { const float w_ = text_w(15, l_) + 32; if (x > 0 && x + w_ > rw) { x = 0; y += 46; } dw_add(kind, v, l_, x, y, w_, 38); x += w_ + 8; } while (0)
#define DW_END() (y += 38 + 22)
  DW_GROUP("What's taken first", "Of the torrents with an episode, the one at the top of this order plays");
  for (int k = 0; k < LV_TS_N; k++) DW_PILL(IT_SORT, k, DW_SORT[k]);
  DW_END(); DW_GROUP("Qualities", "Those switched off are left out");
  for (int k = 0; k < COUNT(DW_QUAL); k++) DW_PILL(IT_QUAL, DW_QUAL[k].v, DW_QUAL[k].l);
  DW_END(); DW_GROUP("Largest file", "Of one episode. Larger ones are left out");
  for (int k = 0; k < COUNT(DW_MOST); k++) DW_PILL(IT_MOST, DW_MOST[k].v, DW_MOST[k].l);
  DW_END(); DW_GROUP("Subtitles first in", "Goes by what a torrent's name says");
  for (int k = 0; lv_torrent_lang(k); k++) DW_PILL(IT_LANG, k, lv_torrent_lang(k));
  DW_END(); DW_GROUP("Censored or not", "Also by its name");
  for (int k = 0; k < COUNT(DW_UNCUT); k++) DW_PILL(IT_UNCUT, k, DW_UNCUT[k]);
  DW_END(); DW_GROUP("HEVC, AV1 and 10-bit", "Heavy going for the Vita: H.264 plays best");
  for (int k = 0; k < COUNT(DW_HEAVY); k++) DW_PILL(IT_HEAVY, k, DW_HEAVY[k]);
  DW_END();
  dw_add(IT_ONLY, 0, "Only what's ready", 0, y, rw, 62); y += 62 + 22;
  DW_GROUP("Wait for one that isn't ready", "Then the next source is tried");
  for (int k = 0; k < COUNT(DW_WAIT); k++) DW_PILL(IT_WAIT, DW_WAIT[k].v, DW_WAIT[k].l);
  DW_END();
  dw_add(IT_RESET, 0, "Reset to defaults", 0, y, 206, 44); y += 44 + 14;
  dw.high = y;
#undef DW_GROUP
#undef DW_PILL
#undef DW_END
  if (dw.sel >= dw.n) dw.sel = dw.n - 1;
}
static int dw_is(const DwItem *i) { // (it's the one chosen, or on)
  switch (i->kind) {
    case IT_SORT: return cfg.dsort == i->val; case IT_QUAL: return !(cfg.dno & i->val); case IT_MOST: return cfg.dmost == i->val; case IT_LANG: return cfg.dlang == i->val;
    case IT_UNCUT: return cfg.duncut == i->val; case IT_HEAVY: return cfg.dheavy == i->val; case IT_ONLY: return cfg.donly; case IT_WAIT: return cfg.dwait == i->val;
  }
  return 0;
}
static const struct { unsigned c; const char *l; } DW_MARK[DB_N] = {[DB_TORBOX] = {RGBA(24, 190, 140, 255), "TB"}, [DB_REAL] = {RGBA(120, 196, 92, 255), "RD"}, [DB_ALL] = {RGBA(255, 196, 52, 255), "AD"}, [DB_PREMIUM] = {RGBA(240, 92, 62, 255), "PM"}, [DB_LINK] = {RGBA(70, 146, 255, 255), "DL"}};
static void dw_mark(int d, float cx, float cy, float r) { // (its two letters on its colour)
  circle(cx, cy, r, DW_MARK[d].c); gloss(cx, cy, r, RGBA(255, 255, 255, 70));
  bold(cx - title_w((int)(r * 0.8f), DW_MARK[d].l) / 2.0f, cy + r * 0.3f, RGBA(18, 12, 16, 255), (int)(r * 0.8f), DW_MARK[d].l, 60);
}
// (one line about a service's key and account, and its colour)
static unsigned dw_says(int d, char *o, size_t cap) {
  const int mine = d == debrid_chosen(), st = mine ? dk.st : dk_was[d].st;
  if (!dkeys[d][0]) { snprintf(o, cap, "No key yet"); return DIM; }
  if (mine && dk.busy) { snprintf(o, cap, "Checking the key\u2026"); return TEXT; }
  if (st == DK_REFUSED) { snprintf(o, cap, "The key isn't taken"); return DK_RED; }
  if (st == DK_UNPAID) { snprintf(o, cap, "No paid plan"); return DK_RED; }
  if (st != DK_GOOD) { snprintf(o, cap, "Key saved"); return TEXT; }
  const long long until = mine ? dk.until : dk_was[d].until;
  const int days = until ? lv_debrid_days(until, (long long)time(NULL)) : -1;
  const char *plan = mine ? dk.plan : dk_was[d].plan;
  if (days >= 0) snprintf(o, cap, "%s%s%d day%s left", plan, plan[0] ? " \u00b7 " : "", days, days == 1 ? "" : "s"); else snprintf(o, cap, "%s", plan[0] ? plan : "Ready");
  return days >= 0 && days < 7 ? DK_AMBER : DK_GREEN;
}
static void dw_do(const DwItem *i) {
  int *const at = i->kind == IT_SORT ? &cfg.dsort : i->kind == IT_MOST ? &cfg.dmost : i->kind == IT_LANG ? &cfg.dlang : i->kind == IT_UNCUT ? &cfg.duncut : i->kind == IT_HEAVY ? &cfg.dheavy : i->kind == IT_WAIT ? &cfg.dwait : NULL;
  if (at) { if (*at == i->val) { sfx(SFX_TICK); return; } *at = i->val; sfx(SFX_SELECT); }
  switch (i->kind) {
    case IT_SVC:
      if (i->val == debrid_chosen()) { if (!dkeys[i->val][0]) debrid_key_ask(); else sfx(SFX_TICK); return; } // (again: its key)
      sfx(SFX_SELECT); debrid_choose(i->val); dw.sure = 0; return;
    case IT_KEY:
      switch (i->val) {
        case B_TYPE: debrid_key_ask(); break;
        case B_PHONE: debrid_phone(); break;
        case B_CHECK: if (!lv_net_online()) { sfx_nope(); say("No Wi-Fi: it can't be checked now"); } else if (!dk.busy) { sfx(SFX_SELECT); debrid_check(1); } break;
        case B_OUT: if (!dw.sure) { dw.sure = 1; dw.sure_at = now_at(); sfx(SFX_TICK); } else { dw.sure = 0; dw.sel = DB_N - 1; debrid_key_set(""); } break;
      }
      return;
    case IT_QUAL: if ((cfg.dno ^ i->val) == LV_TQ_ALL) { sfx_nope(); say("One of them has to stay on"); return; } cfg.dno ^= i->val; sfx_toggle(!(cfg.dno & i->val)); break;
    case IT_ONLY: cfg.donly = !cfg.donly; sfx_toggle(cfg.donly); break;
    case IT_USE: { const int now = ep_debrid_use(-1), is = ep_debrid_use(!now); if (is == now) sfx_nope(); else sfx_toggle(is); return; }
    case IT_RESET: cfg.dsort = cfg.dno = cfg.dmost = cfg.dlang = cfg.duncut = cfg.dheavy = cfg.donly = cfg.dwait = 0; sfx(SFX_DONE); break;
  }
  dk_changed = 1;
  cfg_save();
}
// (the next one that way: along its row, or in the row above or below the one that's nearest. -1: there's none)
static int dw_way(unsigned way) {
  const DwItem *a = &dw.it[dw.sel];
  int to = -1;
  if (a->kind == IT_SVC) return way & SCE_CTRL_UP ? dw.sel - 1 : way & SCE_CTRL_DOWN ? dw.sel + 1 < DB_N - 1 ? dw.sel + 1 : -1 : way & SCE_CTRL_RIGHT ? dw.back >= DB_N - 1 && dw.back < dw.n ? dw.back : DB_N - 1 : -1;
  if (way & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
    const int k = dw.sel + (way & SCE_CTRL_RIGHT ? 1 : -1);
    if (k >= DB_N - 1 && k < dw.n && dw.it[k].y == a->y) return k;
    if (way & SCE_CTRL_RIGHT) return -1;
    dw.back = dw.sel; return debrid_chosen() - 1;
  }
  const float cx = a->x + fminf(a->w, 200) / 2;
  for (int k = DB_N - 1; k < dw.n; k++) {
    const DwItem *b = &dw.it[k];
    if (way & SCE_CTRL_DOWN ? b->y <= a->y : b->y >= a->y) continue;
    if (to < 0 || (b->y != dw.it[to].y ? way & SCE_CTRL_DOWN ? b->y < dw.it[to].y : b->y > dw.it[to].y : fabsf(b->x + fminf(b->w, 200) / 2 - cx) < fabsf(dw.it[to].x + fminf(dw.it[to].w, 200) / 2 - cx))) to = k;
  }
  return to;
}
static void draw_debrid(void) {
  const int svc = debrid_chosen(), has = dkeys[svc][0] != 0;
  const float x = DW_X, y = DW_Y, w = DW_W, h = DW_H, lx = x + 20, rx = lx + DW_LW + 22, rw = DW_W - DW_LW - 62, top = y + DW_TOP, foot = top + DW_ROOM, hi = fmaxf(0, dw.high - DW_ROOM);
  char l[160];
  int act = -1;
  debrid_step(1);
  if (dw.laid != has) dw_lay(has);
  WINDOW(131, GO_BACK, x, y, w, h);
  if (screen == S_SETTINGS) popup_alone(130, win_up); else popup_backdrop(130, win_up);
  rrect(x, y, w, h, 26, SURF);
  sheen(x, y, w, h, 26, 1, 0.3f, 12);
  // ---- the title, and how it stands ----
  circle(x + 44, y + 36, 18, with_alpha(ACC, 60)); icon_sc("key", x + 44, y + 36, 0.85f, ACC);
  title(x + 74, y + 45, TEXT, 26, "Debrid");
  text(x + 74 + title_w(26, "Debrid") + 16, y + 43, DIM, 14, "Torrents, played by your own account");
  { unsigned c; const char *no = debrid_label(&c);
    if (no) key_label(x + w - 24 - key_label_w(no), y + 24, no, c);
    else {
      const int off = !ep_debrid_use(-1);
      const char *s = dk.busy ? "Checking" : off ? "Switched off" : dk.st == DK_GOOD ? "Ready" : "Not checked yet";
      const float sw = text_w(14, s) + 40, sx = x + w - 24 - sw;
      const unsigned sc = dk.st == DK_GOOD && !dk.busy && !off ? DK_GREEN : DIM;
      rrect_round(sx, y + 22, sw, 28, 14, with_alpha(sc, 40));
      if (dk.busy) spinner(sx + 16, y + 36, 6); else circle(sx + 16, y + 36, 4.5f, sc);
      text(sx + 28, y + 41, TEXT, 14, s);
    } }
  // ---- the services ----
  { // (the chosen one's light goes from card to card)
    const float to = top + dw.it[svc - 1].y, at = follow_from(key_of(99, 100, 1), to, to, 0.34f);
    SOFT(at != to);
    glow_box(lx, at, DW_LW, DW_CARD - 4, 18, 10, with_alpha(DW_MARK[svc].c, 40));
    for (int d = 1; d < DB_N; d++) { const float e = win_item(d); GROUP(-20 * (1 - e), 0, 1, 0, 0, e); rrect(lx, top + dw.it[d - 1].y, DW_LW, DW_CARD - 4, 18, with_alpha(SURF2, 150)); }
    { const float e = win_item(svc); GROUP(-20 * (1 - e), 0, 1, 0, 0, e); glass_ex(lx, at, DW_LW, DW_CARD - 4, 0, 18); }
    for (int d = 1; d < DB_N; d++) {
      const DwItem *i = &dw.it[d - 1];
      const float cy = top + i->y, e = win_item(d), is = on_off(key_of(99, 101, d), d == svc);
      GROUP(-20 * (1 - e), 0, sink(key_of(99, 102, d), touch_on(lx, cy, i->w, i->h)), lx + i->w / 2, cy + i->h / 2, e);
      dw_mark(d, lx + 38, cy + i->h / 2, 21);
      bold(lx + 72, cy + 32, mix_col(with_alpha(TEXT, 220), TEXT, is), 18, i->l, 150);
      const unsigned c = dw_says(d, l, sizeof l);
      text_fit(lx + 72, cy + 53, c, 13, l, DW_LW - 112);
      if (is > 0) { GROUP(0, 0, 0.5f + 0.5f * cv_back(is), lx + DW_LW - 24, cy + i->h / 2, is); circle(lx + DW_LW - 24, cy + i->h / 2, 10, ACC); icon_sc("check", lx + DW_LW - 24, cy + i->h / 2, 0.5f, RGBA(20, 12, 16, 255)); }
      if (dw.sel == d - 1 && !touch_mode) focus_ring_box(lx, cy, i->w, i->h, 18);
      if (win_up > 0.5f && hit((int)lx, (int)cy, (int)i->w, (int)i->h)) { dw.sel = d - 1; act = d - 1; }
    }
  }
  // ---- the list beside them ----
  if (dw.follow && dw.sel >= DB_N - 1) { // (what the arrows are on is kept in sight, what it's about too)
    const DwItem *i = &dw.it[dw.sel];
    float to = dw.scroll;
    if (i->y + i->h + 14 - to > DW_ROOM) to = i->y + i->h + 14 - DW_ROOM;
    if (i->y - 62 < to) to = i->kind == IT_KEY ? 0 : i->y - 62;
    to = floorf(fminf(fmaxf(to, 0), hi));
    dw.scroll = to;
  }
  dw.scroll = fminf(dw.scroll, hi + 80);
  if (dw.follow) { dw.go.x = follow_from(key_of(99, 103, 1), dw.scroll, dw.scroll, 0.32f); } else { dw.go.x = follow_from(key_of(99, 103, 1), dw.scroll, dw.scroll, 1); }
  const float at = floorf(dw.go.x + 0.5f), ly = top - at;
  {
    CLIP((int)rx - 8, (int)top - 8, (int)(rx + rw + 12), (int)foot + 8);
    GROUP_AS(list, grp_with(0, at - dw.go.x, 1, 0, 0, 1));
    if (ly + 170 > top - 8) { // the chosen one's account
      const float e = win_item(3);
      GROUP(0, 16 * (1 - e), 1, 0, 0, e);
      rrect(rx, ly, rw, 160, 20, with_alpha(SURF2, 170));
      sheen(rx, ly, rw, 160, 20, 1, 0.5f, 16);
      dw_mark(svc, rx + 40, ly + 42, 24);
      const char *k = dkeys[svc];
      const size_t n = strlen(k);
      if (has) snprintf(l, sizeof l, "Key ending in \u2026%s", k + (n > 4 ? n - 4 : 0)); else snprintf(l, sizeof l, "Your %s API key", debrid_service());
      bold(rx + 78, ly + 34, TEXT, 19, l, (int)rw - 96);
      if (has) {
        const unsigned c = dw_says(svc, l, sizeof l);
        text_fit(rx + 78, ly + 58, c, 15, l, (int)rw - 96);
        text_fit(rx + 18, ly + 88, with_alpha(TEXT, 150), 13, dk.st == DK_REFUSED ? "Keys end when they're made anew on the website: copy the one it shows now." : dk.st == DK_UNPAID ? "The service streams nothing without a paid plan: the source is off until it has one."
                 : lv_debrid_tells(svc) ? "It says which torrents it has ready: those play at once." : "It doesn't say what it has ready beforehand: some take a while at first.", (int)rw - 36);
      } else {
        snprintf(l, sizeof l, "You find it at %s", lv_debrid_where(svc));
        text_fit(rx + 78, ly + 58, DK_AMBER, 15, l, (int)rw - 96);
        text_fit(rx + 18, ly + 88, with_alpha(TEXT, 150), 13, "Kept on this memory card, sent to that service only. Without one Debrid is off.", (int)rw - 36);
      }
    }
    for (int g = 0; g < dw.groups; g++) {
      const float gy = ly + dw.g[g].y;
      if (gy > foot + 8 || gy + 50 < top - 8) continue;
      const float e = win_item(4 + g < 9 ? 4 + g : 9);
      GROUP(0, 16 * (1 - e), 1, 0, 0, e);
      bold(rx + 2, gy + 17, TEXT, 17, dw.g[g].l, (int)rw);
      text_fit(rx + 2, gy + 37, DIM, 13, dw.g[g].say, (int)rw - 4);
    }
    if (dw.sure && now_at() - dw.sure_at > 240) dw.sure = 0;
    static const char *const IC[4] = {"key", "phone", "refresh", "trash"};
    for (int k = DB_N - 1; k < dw.n; k++) {
      const DwItem *i = &dw.it[k];
      const float ix = rx + i->x, iy = ly + i->y, e = win_item(k < 14 ? k - 1 : 12), is = i->kind == IT_KEY || i->kind == IT_RESET || i->kind == IT_ONLY || i->kind == IT_USE ? 0 : on_off(key_of(99, 104 + i->kind, i->val ^ i->val >> 7), dw_is(i));
      const int on = dw.sel == k;
      if (iy > foot + 8 || iy + i->h < top - 8) continue;
      if (i->kind == IT_KEY) {
        const int first = !i->val && !debrid_usable();
        if (key_btn(1, i->val, on, ix, iy, i->w, i->h, IC[i->val], i->val == B_OUT && dw.sure ? "Sure?" : i->l, first, first ? RGBA(16, 10, 14, 255) : i->val == B_OUT && dw.sure ? DK_RED : TEXT, e) && in.tap_y < foot) { dw.sel = k; act = k; }
        continue;
      }
      if (i->kind == IT_RESET) { if (key_btn(2, 0, on, ix, iy, i->w, i->h, "undo", i->l, 0, TEXT, e) && in.tap_y < foot) { dw.sel = k; act = k; } continue; }
      GROUP(0, 16 * (1 - e), sink(key_of(99, 105, k), touch_on(ix, iy, i->w, i->h)), ix + i->w / 2, iy + i->h / 2, e);
      if (i->kind == IT_ONLY || i->kind == IT_USE) {
        const int use = i->kind == IT_USE;
        rrect(ix, iy, i->w, i->h, 18, with_alpha(SURF2, 170));
        bold(ix + 18, iy + 27, TEXT, 17, i->l, (int)i->w - 110);
        text_fit(ix + 18, iy + 48, DIM, 13, use ? "Among the episode sources: off, no torrent's looked for" : lv_debrid_tells(svc) ? "Nothing to wait for: the others aren't shown" : "One that turns out not to be is passed over, not waited for", (int)i->w - 110);
        pill_switch(use ? 41 : 40, ix + i->w - 74, iy + 16, 54, 30, use ? ep_debrid_use(-1) : cfg.donly);
        if (on && !touch_mode) focus_ring_box(ix, iy, i->w, i->h, 18);
      } else {
        rrect_round(ix, iy, i->w, i->h, i->h / 2, mix_col(mix_col(SURF2, TEXT, 0.07f), ACC, 0.86f * is)); // (the chosen ones lit, the rest gray)
        if (is > 0) sheen(ix, iy, i->w, i->h, i->h / 2, 0, 0.55f, (int)(38 * is));
        text(ix + 16, iy + 25, mix_col(with_alpha(TEXT, 205), RGBA(255, 255, 255, 255), is), 15, i->l);
        if (on && !touch_mode) focus_ring_round(ix, iy, i->w, i->h, i->h / 2);
      }
      if (win_up > 0.5f && in.tap_y >= top && in.tap_y < foot && hit((int)ix, (int)iy, (int)i->w, (int)i->h)) { dw.sel = k; act = k; }
    }
    grp_back_to(&list);
  }
  if (hi > 0) { // (more above or below: it fades out there)
    const float up = cv_01(dw.go.x / 30), down = cv_01((hi - dw.go.x) / 30);
    if (up > 0) grad(rx - 8, top - 8, rw + 20, 26, SURF, (int)(255 * up), 0, 0);
    if (down > 0) grad(rx - 8, foot - 18, rw + 20, 26, SURF, 0, (int)(255 * down), 0);
    const float th = DW_ROOM * DW_ROOM / dw.high;
    rrect_round(x + w - 12, top, 4, DW_ROOM, 2, with_alpha(TEXT, 22));
    rrect_round(x + w - 12, top + (DW_ROOM - th) * cv_01(dw.go.x / hi), 4, th, 2, with_alpha(ACC, 220));
  }
  text_center((int)(x + w / 2), (int)(y + h - 14), DIM, 13, dw.sel < DB_N - 1 ? "\u2715 This one    \u2192 Its key and what's wanted    \u25cb Done" : "\u2715 Choose    \u2190 The services    \u25cb Done");
  win_done(26);
  if (win_up <= 0.5f) return;
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE))) { in.tap = 0; in.pressed = 0; dw.on = 0; sfx(SFX_CLOSE); return; }
  // ---- a finger scrolls the list; the arrows and the stick go from one to the next ----
  const int over = in.down_x > rx - 8 && in.down_y > top - 8;
  if (in.touching && over) { if (in.moved) dw.follow = 0; if (!dw.follow) scroll_drag(&dw.scroll, -in.drag_dy, hi); dw.v = 0; }
  if (in.flicked && over) { dw.v = -in.fvy * 1.4f; dw.follow = 0; }
  if (!in.touching && !dw.follow) scroll_run(&dw.scroll, &dw.v, hi);
  in.pressed |= stick_dirs();
  const unsigned way = in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
  if (way) {
    if (!dw.follow && dw.sel >= DB_N - 1) for (int k = DB_N - 1; k < dw.n; k++) if (dw.it[k].y >= dw.scroll + 8) { if (dw.it[dw.sel].y < dw.scroll || dw.it[dw.sel].y > dw.scroll + DW_ROOM) dw.sel = k; break; } // (scrolled away: from what's in sight)
    const int to = dw_way(way);
    if (to >= 0) { dw.sel = to; dw.follow = 1; sfx(SFX_TICK); } else sfx_bump();
  }
  if (in.pressed & SCE_CTRL_CROSS) act = dw.sel;
  if (act < 0) return;
  in.tap = 0; in.pressed = 0;
  const DwItem go = dw.it[act];
  dw_do(&go);
}

// The Browser's first window, what's under Debrid's row there: where a key's to be had, or how the one there does, and two
// buttons (lit: the one the arrows are on, below 0 none). The one tapped, -1 none
static int debrid_setup(float x, float y, float w, int lit) {
  const char *key = dk_bare(dk_key());
  const size_t n = strlen(key);
  const int bad = dk.st == DK_REFUSED || dk.st == DK_UNPAID;
  int act = -1;
  char l[200], p[64];
  debrid_step(1);
  if (!n) snprintf(l, sizeof l, "It works with your own account's API key: TorBox, Real-Debrid, AllDebrid,");
  else {
    debrid_plan(p, sizeof p);
    snprintf(l, sizeof l, "%s \u00b7 %s", debrid_service(), dk.st == DK_GOOD ? p[0] ? p : "your account can be used" : dk.st == DK_REFUSED ? "the key isn't taken" : dk.st == DK_UNPAID ? "an account without a paid plan" : dk.busy ? "asking the service\u2026" : "the account couldn't be looked at yet");
  }
  text_fit(x + 14, y + 16, n ? bad ? DK_RED : dk.st == DK_GOOD ? DK_GREEN : TEXT : TEXT, 14, l, (int)w - 28);
  if (n) snprintf(l, sizeof l, "Key ending in \u2026%s", key + (n > 4 ? n - 4 : 0)); else snprintf(l, sizeof l, "Premiumize or Debrid-Link");
  text_fit(x + 14, y + 37, DIM, 14, l, (int)w - 28);
  const float bw = (w - 10) / 2, by = y + 52;
  const int first = !debrid_usable();
  if (key_btn(0, 0, lit == 0, x, by, bw, 48, "sliders", "Set it up", first, first ? RGBA(16, 10, 14, 255) : TEXT, win_item(4))) act = 0;
  if (key_btn(0, 1, lit == 1, x + bw + 10, by, bw, 48, "phone", "Key from a phone", 0, TEXT, win_item(5))) act = 1;
  return act;
}
