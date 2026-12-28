// Debrid: torrents, by an account at TorBox or Real-Debrid (core/debrid.c does the work). It takes an API key of that account:
// till there's one the source is off, locked, and nothing of it is asked for; nor with a key the service turns down.
// Here: the key, what the service says of it, and the window for both.
// (part of main.c's one translation unit: #included there, in order; see main.c)
enum { DK_NONE, DK_ASKING, DK_UNTOLD, DK_GOOD, DK_REFUSED, DK_UNPAID }; // (untold: the service couldn't be asked yet: it's used, and asked again)
static struct { int st, busy, gen, told, read; long long until; char plan[24]; unsigned next; } dk; // (told: it was asked for, so it's said; gen: the key it's about)
static struct { volatile int done; int gen, r; LvDebridAcct a; char why[LV_WHY]; } dk_got; // (the thread's answer)
typedef struct { int gen; char key[100]; } DkJob;
static struct { int on, sel, sure; unsigned sure_at; } dw; // (the window; sure: "Remove" was pressed once)

static const char *dk_key(void) {
  const int s = debrid_site();
  if (!dk.read) { dk.read = 1; web_start(); wlists_load(); } // (the keys are kept with the Browser's lists, by the names of its sites, your own too)
  return s >= 0 ? wkeys[s] : "";
}
static int debrid_usable(void) { return dk_key()[0] && dk.st != DK_REFUSED && dk.st != DK_UNPAID; }
static const char *debrid_service(void) { return lv_debrid_name(lv_debrid_svc(dk_key())); }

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
static void debrid_key_ask(void) {
  if (ime_open) return;
  sfx(SFX_OPEN);
  ime_start(26, dk_key()[0] ? "The new API key, from TorBox or Real-Debrid" : "Your API key, from TorBox or Real-Debrid", "", 0);
}
// Its account's key, typed in or sent from a phone; none: it's taken out
static void debrid_key_set(const char *got) {
  char key[100]; size_t n = 0;
  for (; *got && n + 1 < sizeof key; got++) if (isalnum((unsigned char)*got) || *got == '-') key[n++] = *got;
  key[n] = 0;
  const int svc = lv_debrid_svc(key), site = debrid_site();
  if (site < 0) return;
  if (n && !svc) { sfx_nope(); say("That isn't the shape of a TorBox or Real-Debrid key: a letter may be missing"); return; }
  if (!n && !dk_key()[0]) return;
  dk_key(); // (the others are read before they're all written again)
  pthread_mutex_lock(&wmx);
  snprintf(wkeys[site], sizeof wkeys[site], "%s", key);
  pthread_mutex_unlock(&wmx);
  wkeys_save();
  dk.gen++; dk.st = n ? DK_UNTOLD : DK_NONE; dk.until = 0; dk.plan[0] = 0; dk.next = 0;
  memset(key, 0, sizeof key);
  if (n) ep_debrid_on();
  ep_debrid_anew();
  if (!n) { sfx(SFX_CLOSE); say("The key was removed: Debrid is off"); }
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
static int debrid_shown(void) { return dw.on; }
static void debrid_open(void) { memset(&dw, 0, sizeof dw); dw.on = 1; dk.next = 0; sfx(SFX_OPEN); }
static int dw_btn(int k, float x, float y, float w, const char *ic, const char *l, int main_, unsigned col) {
  const float in_ = win_item(4 + k);
  GROUP(0, 14 * (1 - in_), sink(key_of(98, k, 1), touch_on(x, y, w, 48)), x + w / 2, y + 24, in_);
  rrect(x, y, w, 48, 14, main_ ? RGBA(255, 255, 255, 255) : RGBA(255, 255, 255, 34));
  const int tw = text_w(16, l) + 26;
  icon_sc(ic, x + (w - tw) / 2 + 9, y + 24, 0.72f, col); text(x + (w - tw) / 2 + 26, y + 30, col, 16, l);
  if (dw.sel == k && !touch_mode) focus_ring_box(x, y, w, 48, 14);
  return win_up > 0.5f && hit((int)x, (int)y, (int)w, 48);
}
static void dw_row(int k, float x, float y, float w, const char *ic, unsigned col, const char *l, const char *sub) {
  const float in_ = win_item(1 + k);
  GROUP(0, 12 * (1 - in_), 1, 0, 0, in_);
  rrect_round(x, y, w, 56, 16, RGBA(255, 255, 255, 14));
  circle(x + 30, y + 28, 17, with_alpha(col, 46));
  icon_sc(ic, x + 30, y + 28, 0.72f, col);
  bold(x + 60, y + 25, TEXT, 17, l, (int)w - 76);
  text_fit(x + 60, y + 45, with_alpha(TEXT, 180), 14, sub, (int)w - 76);
}
static void debrid_phone(void) {
  if (!loaded_vault) { sfx_nope(); say("Open your vault first"); return; } // (what comes from the page is taken with it)
  sfx(SFX_OPEN); wf_return = screen; wf_last[0] = 0; wf_debrid = 1; screen = S_WIFI;
}
static void draw_debrid(void) {
  enum { B_TYPE, B_PHONE, B_CHECK, B_OUT, B_SHUT };
  const char *key = dk_key();
  const int has = key[0] != 0, w = 660, h = 392, x = (W - w) / 2, y = (H - h) / 2;
  char l[160], p[64];
  debrid_step(1);
  WINDOW(131, GO_BACK, x, y, w, h);
  popup_backdrop(130, win_up);
  glass_ex(x, y, w, h, 1, 26);
  bold(x + 28, y + 42, TEXT, 26, "Debrid", 200);
  { unsigned c; const char *no = debrid_label(&c); // (how it stands, on the right)
    if (no) key_label(x + w - 28 - key_label_w(no), y + 22, no, c);
    else {
      const char *s = dk.busy ? "Checking the key\u2026" : dk.st == DK_GOOD ? "Ready" : "Not checked yet";
      const float sx = x + w - 28 - text_w(15, s);
      if (dk.busy) spinner(sx - 16, y + 34, 7); else circle(sx - 13, y + 34, 5, dk.st == DK_GOOD ? DK_GREEN : DIM);
      text(sx, y + 39, TEXT, 15, s);
    } }
  text_wrap(x + 28, y + 72, with_alpha(TEXT, 200), 15, !has ? "Episodes from torrents, streamed by your own TorBox or Real-Debrid account. Until you enter that account's API key, this source stays off: it's never searched and never used."
            : dk.st == DK_REFUSED ? "The service turns this key down, so the source is off. Keys end when they're made anew on the website: copy the one it shows now."
            : dk.st == DK_UNPAID ? "The key works, but its account has no paid plan, and the service streams nothing without one. The source is off until it has."
            : "Episodes from torrents, streamed by your own account. What it has ready is taken first; the rest it has to fetch before it plays.", w - 56, 21);
  const float ry = y + 140;
  if (!has) {
    dw_row(0, x + 24, ry, w - 48, "key", DK_AMBER, "TorBox", "The key: torbox.app \u203a Settings \u203a API key");
    dw_row(1, x + 24, ry + 64, w - 48, "key", DK_AMBER, "Real-Debrid", "The key: real-debrid.com/apitoken");
    text_fit(x + 28, ry + 148, with_alpha(TEXT, 150), 13, "It's kept on this memory card only, and sent to nobody but that service.", w - 56);
  } else {
    const int bad = dk.st == DK_REFUSED || dk.st == DK_UNPAID, days = dk.until ? lv_debrid_days(dk.until, (long long)time(NULL)) : -1;
    const size_t n = strlen(key);
    debrid_plan(p, sizeof p);
    snprintf(l, sizeof l, "Key ending in \u2026%s", key + (n > 4 ? n - 4 : 0));
    dw_row(0, x + 24, ry, w - 48, "key", bad ? DK_RED : DK_GREEN, debrid_service(), l);
    dw_row(1, x + 24, ry + 64, w - 48, dk.st == DK_GOOD ? "check" : bad ? "xmark" : "info", dk.st == DK_GOOD ? days >= 0 && days < 7 ? DK_AMBER : DK_GREEN : bad ? DK_RED : DIM,
           dk.st == DK_GOOD ? p[0] ? p : "Your account can be used" : dk.st == DK_REFUSED ? "The key isn't taken" : dk.st == DK_UNPAID ? "A free account" : dk.busy ? "Asking the service\u2026" : "The account couldn't be looked at yet",
           dk.st == DK_GOOD ? days >= 0 && days < 7 ? "It runs out soon" : "Your account, as the service has it" : bad ? "Debrid isn't used" : "It's asked again by itself");
    text_fit(x + 28, ry + 148, with_alpha(TEXT, 150), 13, lv_debrid_svc(key) == DB_TORBOX ? "TorBox says which torrents it has ready: those play at once." : "Real-Debrid doesn't say what it has ready: some take a while at first.", w - 56);
  }
  // ---- what can be done ----
  if (dw.sure && now_at() - dw.sure_at > 240) dw.sure = 0;
  const char *IC[4], *NM[4]; int DO[4], n = 0, act = -1;
  IC[n] = "key"; NM[n] = has ? "Change the key" : "Enter the key"; DO[n++] = B_TYPE;
  IC[n] = "phone"; NM[n] = has ? "From a phone" : "Send it from a phone"; DO[n++] = B_PHONE;
  if (has) { IC[n] = "refresh"; NM[n] = "Check"; DO[n++] = B_CHECK; IC[n] = "trash"; NM[n] = dw.sure ? "Sure?" : "Remove"; DO[n++] = B_OUT; }
  else { IC[n] = "xmark"; NM[n] = "Not now"; DO[n++] = B_SHUT; }
  if (dw.sel >= n) dw.sel = n - 1;
  { static const float SHARE[2][4] = {{0.33f, 0.40f, 0.27f}, {0.31f, 0.28f, 0.19f, 0.22f}}; // (of the row, for each one's words)
    const float all = w - 48 - 10 * (n - 1); float bx = x + 24;
    for (int k = 0; k < n; k++) { const float bw = all * SHARE[has][k]; const int first = !k && !debrid_usable(); if (dw_btn(k, bx, y + h - 72, bw, IC[k], NM[k], first, first ? RGBA(16, 10, 14, 255) : DO[k] == B_OUT && dw.sure ? DK_RED : TEXT)) { dw.sel = k; act = k; } bx += bw + 10; } }
  win_done(26);
  if (win_up <= 0.5f) return;
  if (away(x, y, w, h) || (in.pressed & SCE_CTRL_CIRCLE)) { in.tap = 0; in.pressed = 0; dw.on = 0; sfx(SFX_CLOSE); return; }
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int to = dw.sel + (in.pressed & SCE_CTRL_RIGHT ? 1 : -1); if (to >= 0 && to < n) { dw.sel = to; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) sfx_bump();
  if (in.pressed & SCE_CTRL_CROSS) act = dw.sel;
  if (act < 0) return;
  in.tap = 0; in.pressed = 0;
  switch (DO[act]) {
    case B_TYPE: debrid_key_ask(); break;
    case B_PHONE: debrid_phone(); break;
    case B_CHECK: if (!lv_net_online()) { sfx_nope(); say("No Wi-Fi: it can't be checked now"); } else if (!dk.busy) { sfx(SFX_SELECT); debrid_check(1); } break;
    case B_OUT: if (!dw.sure) { dw.sure = 1; dw.sure_at = now_at(); sfx(SFX_TICK); } else { dw.sure = 0; dw.sel = 0; debrid_key_set(""); } break;
    case B_SHUT: dw.on = 0; sfx(SFX_CLOSE); break;
  }
}

// The Browser's first window, its step for this: where a key's to be had and two buttons, or how the key there is does.
// at: the button the arrows are on, -1 none of them (✕ is the window's own then)
static void debrid_setup(float x, float y, float w, unsigned since, int dir, int *at) {
  const char *key = dk_key();
  const size_t n = strlen(key);
  const int was = dw.sel;
  int act = -1;
  char l[160], p[64];
  debrid_step(1);
  const float d = cv_out3(run(since, 16));
  GROUP((1 - d) * 70 * (dir < 0 ? -1 : 1), 0, 1, 0, 0, d);
  if (!n) {
    dw_row(0, x, y, w, "key", DK_AMBER, "TorBox", "Your key: torbox.app \u203a Settings \u203a API key");
    dw_row(1, x, y + 64, w, "key", DK_AMBER, "Real-Debrid", "Your key: real-debrid.com/apitoken");
  } else {
    const int bad = dk.st == DK_REFUSED || dk.st == DK_UNPAID;
    debrid_plan(p, sizeof p);
    snprintf(l, sizeof l, "Key ending in \u2026%s", key + (n > 4 ? n - 4 : 0));
    dw_row(0, x, y, w, "key", bad ? DK_RED : DK_GREEN, debrid_service(), l);
    dw_row(1, x, y + 64, w, dk.st == DK_GOOD ? "check" : bad ? "xmark" : "info", dk.st == DK_GOOD ? DK_GREEN : bad ? DK_RED : DIM,
           dk.st == DK_GOOD ? p[0] ? p : "Your account can be used" : dk.st == DK_REFUSED ? "The key isn't taken" : dk.st == DK_UNPAID ? "An account without a paid plan" : dk.busy ? "Asking the service\u2026" : "The account couldn't be looked at yet",
           dk.st == DK_GOOD ? "Debrid is on" : bad ? "Debrid stays off" : "It's asked again by itself");
  }
  { unsigned c; const char *no = debrid_label(&c); if (no) key_label(x + w - 14 - key_label_w(no), y + 16, no, c); }
  dw.sel = touch_mode ? -1 : *at;
  const float bw = (w - 10) / 2, by = y + 134;
  const unsigned dark = RGBA(16, 10, 14, 255);
  if (dw_btn(0, x, by, bw, "key", n ? "Change the key" : "Enter the key", !debrid_usable(), debrid_usable() ? TEXT : dark)) act = 0;
  if (dw_btn(1, x + bw + 10, by, bw, "phone", n ? "From a phone" : "Send it from a phone", 0, TEXT)) act = 1;
  dw.sel = was;
  if (win_up <= 0.5f) return;
  in.pressed |= stick_dirs();
  const unsigned way = in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP | SCE_CTRL_DOWN);
  if (way && *at < 0) { if (way & SCE_CTRL_DOWN) sfx_bump(); else { *at = way & SCE_CTRL_RIGHT ? 1 : 0; sfx(SFX_TICK); } }
  else if (way & SCE_CTRL_DOWN) { *at = -1; sfx(SFX_TICK); }
  else if (way & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int to = way & SCE_CTRL_RIGHT ? 1 : 0; if (to != *at) { *at = to; sfx(SFX_TICK); } else sfx_bump(); }
  else if (way) sfx_bump();
  if (*at >= 0 && (in.pressed & SCE_CTRL_CROSS)) act = *at;
  in.pressed &= ~way;
  if (act < 0) return;
  in.tap = 0; in.pressed = 0; *at = -1; // (back with a key, ✕ is the window's own again: on to the next step)
  if (!act) debrid_key_ask(); else debrid_phone();
}
