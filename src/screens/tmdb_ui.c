// The key for The Movie Database (core/tmdb.c looks up shows' logos there): typed in, sent from a phone, looked at, taken out; its window.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static struct { int st, busy, gen, read, on, sel, sure; unsigned sure_at, next; } tk; // (st: DK_NONE...; on: the window's up)
static struct { volatile int done; int gen, r; char why[LV_WHY]; } tk_got; // (the thread's answer)
typedef struct { int gen; char key[LV_TMDB_KEY]; } TkJob;

static void *tk_main(void *arg) {
  TkJob *j = arg;
  const char *err = NULL;
  LvHttp *h = lv_http_new();
  tk_got.r = h ? lv_tmdb_check(h, j->key, NULL, &err) : -1;
  snprintf(tk_got.why, sizeof tk_got.why, "%s", err ? err : "No answer");
  tk_got.gen = j->gen;
  if (h) lv_http_free(h);
  memset(j, 0, sizeof *j);
  free(j);
  flag_set(tk_got.done, 1);
  return NULL;
}
static void tmdb_check(void) {
  TkJob *j = tk.busy || !tmdb_key[0] ? NULL : calloc(1, sizeof *j);
  if (!j) return;
  j->gen = tk.gen;
  snprintf(j->key, sizeof j->key, "%s", tmdb_key);
  tk.busy = 1; tk_got.done = 0;
  if (!aside(tk_main, j, 256)) { memset(j, 0, sizeof *j); free(j); tk.busy = 0; }
}
static void tmdb_put(const char *key) { // (what the picture threads go by)
  pthread_mutex_lock(&tkmx);
  snprintf(tmdb_key, sizeof tmdb_key, "%s", key);
  tmdb_bad = 0;
  pthread_mutex_unlock(&tkmx);
  tmdb_ver++;
}
// Each frame: the key's read as the app starts, what was said of it is taken, and a look-up that was refused is heard of
static void tmdb_step(void) {
  if (!tk.read && flag_get(kept_all)) {
    char ln[LV_TMDB_KEY] = "";
    Lines f = kept_lines(DATA "/tmdb_key.txt");
    line_next(&f, ln, sizeof ln);
    lines_end(&f);
    ln[strcspn(ln, "\r\n")] = 0;
    tk.read = 1;
    if (lv_tmdb_fits(ln)) { tmdb_put(ln); tk.st = DK_UNTOLD; }
    memset(ln, 0, sizeof ln);
  }
  if (tk.st >= DK_UNTOLD && tk.st != DK_REFUSED && flag_get(tmdb_bad)) { tk.st = DK_REFUSED; tmdb_ver++; }
  if (!tk.busy || !flag_get(tk_got.done)) return;
  tk.busy = 0;
  if (tk_got.gen != tk.gen) { tmdb_check(); return; } // (another key since)
  if (tk_got.r < 0) { sfx(SFX_ERROR); say(tk_got.why); return; }
  tk.st = tk_got.r ? DK_GOOD : DK_REFUSED;
  flag_set(tmdb_bad, !tk_got.r);
  tmdb_ver++;
  sfx(tk_got.r ? SFX_DONE : SFX_ERROR);
  say(tk_got.r ? "TMDB took your key: more shows get their own logos" : "TMDB didn't take that key");
}
static void tmdb_key_ask(void) {
  if (ime_open) return;
  sfx(SFX_OPEN);
  ime_start(27, tmdb_key[0] ? "Your new TMDB key" : "Your TMDB key", "", 0);
}
static void tmdb_key_set(const char *got) { // (typed in, or sent from a phone; none: it's taken out)
  char key[LV_TMDB_KEY]; size_t n = 0;
  for (; *got && n + 1 < sizeof key; got++) if (isalnum((unsigned char)*got) || strchr("-_.", *got)) key[n++] = *got;
  key[n] = 0;
  if (n && !lv_tmdb_fits(key)) { sfx_nope(); say("That isn't the shape of a TMDB key: a letter may be missing"); return; }
  if (!n && !tmdb_key[0]) return;
  tk.read = 1;
  tmdb_put(key);
  tk.gen++; tk.st = n ? DK_UNTOLD : DK_NONE;
  MemF f = {0};
  mf_printf(&f, "%s\n", key);
  file_save(DATA "/tmdb_key.txt", &f);
  memset(key, 0, sizeof key);
  if (!n) { sfx(SFX_CLOSE); say("The TMDB key was removed"); }
  else if (!lv_net_online()) { sfx(SFX_DONE); say("Key saved. It's checked once there's Wi-Fi"); }
  else { sfx(SFX_DONE); tmdb_check(); }
}
static const char *tmdb_row(void) { return !tmdb_key[0] ? "Add your key" : tk.busy ? "Checking\u2026" : tk.st == DK_REFUSED ? "Key refused" : "Key set"; }
static int tmdb_row_on(void) { return tmdb_key[0] && tk.st != DK_REFUSED; }

static int tmdb_shown(void) { return tk.on; }
static void tmdb_open(void) { tk.on = 1; tk.sel = tk.sure = 0; sfx(SFX_OPEN); }
static void draw_tmdb(void) {
  const float w = 660, h = 372, x = (W - w) / 2, y = (H - h) / 2, rw = w - 48;
  const int has = tmdb_key[0] != 0, bad = tk.st == DK_REFUSED;
  const unsigned c = !has ? DK_AMBER : bad ? DK_RED : tk.st == DK_GOOD ? DK_GREEN : DIM;
  char l[160];
  WINDOW(132, GO_BACK, x, y, w, h);
  popup_alone(130, win_up);
  rrect(x, y, w, h, 26, SURF);
  sheen(x, y, w, h, 26, 1, 0.3f, 12);
  circle(x + 44, y + 40, 18, with_alpha(ACC, 60)); icon_sc("star", x + 44, y + 40, 0.85f, ACC);
  title(x + 74, y + 49, TEXT, 26, "The Movie Database");
  { const char *s = !has ? "No key yet" : tk.busy ? "Checking" : bad ? "Key refused" : tk.st == DK_GOOD ? "Ready" : "Key set";
    const float sw = text_w(14, s) + 40, sx = x + w - 24 - sw;
    rrect_round(sx, y + 26, sw, 28, 14, with_alpha(c, 40));
    if (tk.busy) spinner(sx + 16, y + 40, 6); else circle(sx + 16, y + 40, 4.5f, c);
    text(sx + 28, y + 45, TEXT, 14, s); }
  text_wrap((int)x + 26, (int)y + 90, with_alpha(TEXT, 200), 15, "With your own free key, the app also looks there for shows' real logos: the banner and a show's page write its name as its makers do. A show's names are sent, your key to nobody else.", (int)w - 52, 21);
  { const float e = win_item(1), by = y + 152;
    const size_t n = strlen(tmdb_key);
    GROUP(0, 14 * (1 - e), 1, 0, 0, e);
    rrect(x + 24, by, rw, 74, 20, with_alpha(SURF2, 170)); sheen(x + 24, by, rw, 74, 20, 1, 0.5f, 16);
    circle(x + 62, by + 37, 20, with_alpha(c, 50)); icon_sc("key", x + 62, by + 37, 0.85f, c);
    if (has) snprintf(l, sizeof l, "Key ending in \u2026%s", tmdb_key + (n > 4 ? n - 4 : 0)); else snprintf(l, sizeof l, "Your TMDB key");
    bold(x + 96, by + 33, TEXT, 18, l, (int)rw - 96);
    text_fit(x + 96, by + 56, has ? bad ? DK_RED : DIM : DK_AMBER, 14, !has ? "At themoviedb.org \u203a Settings \u203a API: the API key or the read access token" : bad ? "It isn't taken: copy the one their website shows now" : lv_tmdb_fits(tmdb_key) == 2 ? "A read access token" : "An API key", (int)rw - 96); }
  text_fit(x + 26, y + 252, with_alpha(TEXT, 130), 12, "This product uses the TMDB API but is not endorsed or certified by TMDB.", (int)w - 52);
  if (tk.sure && now_at() - tk.sure_at > 240) tk.sure = 0;
  const int n = has ? 4 : 2;
  static const char *const IC[4] = {"key", "phone", "refresh", "trash"};
  static const float P[2][4] = {{0.5f, 0.5f}, {0.25f, 0.31f, 0.21f, 0.23f}};
  int act = -1;
  if (tk.sel >= n) tk.sel = n - 1;
  float bx = x + 24;
  for (int k = 0; k < n; k++) {
    const float bw = (rw - 8 * (n - 1)) * P[has][k]; const int first = !k && !tmdb_row_on();
    const char *const L[4] = {has ? "New key" : "Enter the key", "From a phone", "Check", tk.sure ? "Sure?" : "Remove"};
    if (key_btn(3, k, tk.sel == k, bx, y + h - 72, bw, 48, IC[k], L[k], first, first ? RGBA(16, 10, 14, 255) : k == 3 && tk.sure ? DK_RED : TEXT, win_item(2 + k))) { tk.sel = k; act = k; }
    bx += bw + 8;
  }
  win_done(26);
  if (win_up <= 0.5f) return;
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE))) { in.tap = 0; in.pressed = 0; tk.on = 0; sfx(SFX_CLOSE); return; }
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int to = tk.sel + (in.pressed & SCE_CTRL_RIGHT ? 1 : -1); if (to >= 0 && to < n) { tk.sel = to; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) sfx_bump();
  if (in.pressed & SCE_CTRL_CROSS) act = tk.sel;
  if (act < 0) return;
  in.tap = 0; in.pressed = 0;
  switch (act) {
    case 0: tmdb_key_ask(); break;
    case 1: if (!loaded_vault) { sfx_nope(); say("Open your vault first"); break; } sfx(SFX_OPEN); wf_return = screen; wf_last[0] = 0; wf_debrid = 2; screen = S_WIFI; break;
    case 2: if (!lv_net_online()) { sfx_nope(); say("No Wi-Fi: it can't be checked now"); } else if (!tk.busy) { sfx(SFX_SELECT); tmdb_check(); } break;
    case 3: if (!tk.sure) { tk.sure = 1; tk.sure_at = now_at(); sfx(SFX_TICK); } else { tk.sure = 0; tk.sel = 0; tmdb_key_set(""); } break;
  }
}
static void tmdb_told(char *o, size_t cap, unsigned *col) { // (one line for the Wi-Fi screen it's sent through)
  *col = !tmdb_key[0] ? DK_AMBER : tk.st == DK_REFUSED ? DK_RED : tk.st == DK_GOOD ? DK_GREEN : TEXT;
  snprintf(o, cap, "%s", !tmdb_key[0] ? "No key here yet" : tk.busy ? "Asking TMDB about the key\u2026" : tk.st == DK_REFUSED ? "TMDB doesn't take this key" : tk.st == DK_GOOD ? "TMDB took the key" : "The key is saved");
}
