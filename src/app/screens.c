// The screens, notices, the hold swell, the low-battery card.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- screens ----------
enum { S_PICK, S_LOCKED, S_UNLOCKING, S_LIBRARY, S_VIEWER, S_SETTINGS, S_COVER, S_WEB, S_WEBVIEW, S_SHOW, S_DRIVE, S_PIN, S_STATS, S_WIFI, S_CALC, S_CLEAN, S_HEALTH, S_VIDEOS, S_MANGA, S_BOOK, S_READER, S_FAVS, S_TEST, S_DUPES, S_COMICS };
static volatile int screen = S_PICK; static int cover_return = S_LIBRARY; // (screen: other threads look at it too)
static int screen_now(void) { return screen; }
// (screens/clean.c, for those before it: its page opened, the vault's items elsewhere; and the most room its card has)
#define CL_PW 820
#define CL_PH 396
static void clean_open(void);
static void clean_moved(const int *to, int n0);
static void health_again(void);
static char found[16][512];
static unsigned char found_locked[16]; // (an Untraceable one)
static int nfound, pick_sel;
static char message[256];
static unsigned message_until;
static unsigned message_at, err_at; static int err_kind; // (when it was said; the last error or refusal heard, and which)
static float foot_h; static unsigned foot_no; // (a page with something of its own over the tab bar, this frame: what's said goes above it)
static void foot_is(float h) { foot_h = h; foot_no = drawn_no; }
static void say(const char *m) { snprintf(message, sizeof message, "%s", m); lv_utf8_whole(message); message_until = frame_no + 150; message_at = now_at(); }
// Something that goes on for a while, said until it's over (a list being asked for anew): `how` is looked at every
// frame, 0: still at it, 1: done, and then it says `done` with a check, 2: it isn't any more, and it just goes.
static struct { int (*how)(void); const char *done; unsigned at, over; } going; // (at: when it was said, 0: nothing's going on; over: when it was done)
static void say_going(const char *m, const char *done, int (*how)(void)) { say(m); going.how = how; going.done = done; going.at = message_at; going.over = 0; }
static void going_look(void) {
  if (!going.at) return;
  if (message_at != going.at) { going.at = 0; return; } // (something else has been said over it)
  if (going.over) return;
  const int st = going.how();
  message_until = frame_no + 60;
  if (!st || frame_no - going.at < 34) return; // (long enough to be seen for what it is)
  if (st != 1) { message_until = frame_no + 8; going.at = 0; return; }
  going.over = now_at();
  snprintf(message, sizeof message, "%s", going.done);
  message_until = frame_no + 100;
  sfx(SFX_DONE);
}
// (an error or a refusal heard: the message said with it, in the same frame or the next, gets its mark)
static void err_watch(void) {
  static unsigned e0, n0;
  if (sfx_n_error != e0) { e0 = sfx_n_error; err_at = frame_no; err_kind = 2; }
  else if (sfx_n_nope != n0) { n0 = sfx_n_nope; err_at = frame_no; err_kind = 1; }
}
// ---------- a hold building: a low swell that climbs while a finger rests on something that opens when
// held (a card's quick actions), cut the moment the finger moves or lifts; its click when it opens ----------
static int charge_h, charge_touch;
static void charge_begin(int touch) { if (!charge_h) { charge_h = sfx_charge(); charge_touch = touch; } }
static void charge_end(void) { if (charge_h) { sfx_stop(charge_h); charge_h = 0; } }
// (each frame: started over a card from 6 frames held; let go or moved: stopped)
static void charge_at(int over) {
  if (over && in.touching && !in.moved && !in.multi && just(in.down_frame, 6)) charge_begin(1);
}
static void charge_watch(void) { if (charge_h && charge_touch && (!in.touching || in.moved || in.multi)) charge_end(); }

// ---------- the battery low: a card that says so, once a run ----------
// (looked at every ten seconds; the first time it's 15% or less and not charging, a glass card drops in
//  over the screen. It never comes back in that run, and it changes nothing: the app runs as it did)
static unsigned mix_col(unsigned a, unsigned b, float t);
static unsigned batt_at; // (the frame the card came; 0: not up)
static int batt_done;    // (it has been shown: never again this run)
static Spring batt_sp; static float batt_t; // (0..1: how far in it is, on a spring)
static int batt_pc;
static void batt_watch(void) {
  if (!batt_done && every(600)) {
    int pc = scePowerGetBatteryLifePercent();
    if (pc >= 0 && pc <= 15 && !scePowerIsBatteryCharging() && screen != S_COVER && screen != S_CALC) {
      batt_done = 1; batt_at = frame_no; batt_pc = pc; sfx(SFX_TICK);
    }
  }
  if (!batt_at) return;
  int up = frame_no - batt_at < 420; // (seven seconds, then it goes by itself)
  if (screen == S_COVER || screen == S_CALC) up = 0;
  if (up && frame_no - batt_at > 12 && (in.tap || (in.pressed & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE)))) up = 0;
  if (up) { in.pressed &= ~(SCE_CTRL_CROSS | SCE_CTRL_CIRCLE); in.tap = 0; } // (the tap that puts it away does nothing under it)
  else if (frame_no - batt_at < 420 && (in.tap || in.pressed)) { in.tap = 0; in.pressed = 0; }
  batt_t = spring(&batt_sp, up ? 1 : 0, up ? 0.22f : 0.28f, up ? 0.78f : 1, 0.004f);
  if (!up && batt_t < 0.01f) { batt_at = 0; batt_t = 0; batt_sp = (Spring){0}; }
  else if (!up && frame_no - batt_at < 420) batt_at = frame_no - 420; // (going: the timer done, so it isn't held)
}
static void batt_draw(void) {
  if (!batt_at || batt_t <= 0.01f) return;
  const int a = 255;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(85 * cv_01(batt_t)))); // (the screen behind dimmed a little)
  float bw = 470, bh = 168, bx = W / 2 - bw / 2, by = H / 2 - bh / 2;
  GROUP(0, (1 - batt_t) * 44, 0.88f + 0.12f * batt_t, W / 2, H / 2, batt_t * 1.4f);
  unsigned warm = RGBA(0xff, 0x8a, 0x5c, 255);
  rrect_round(bx, by + 5, bw, bh, 26, RGBA(0, 0, 0, a / 3));
  rrect_round(bx, by, bw, bh, 26, with_alpha(mix_col(SURF2, RGBA(0, 0, 0, 255), 0.35f), a * 240 / 255));
  rrect_round(bx + 1, by, bw - 2, bh, 26, with_alpha(TEXT, a / 9));
  rrect_round(bx + 2, by + 1, bw - 4, bh - 2, 25, with_alpha(mix_col(SURF2, ACC, 0.18f), a * 240 / 255));
  sheen(bx + 2, by + 1, bw - 4, bh - 2, 25, 0, 0.4f, a / 9); // (the glass's shine)
  // (a little battery, its last sliver of charge breathing)
  float ix = W / 2 - 24, iy = by + 26;
  rrect_round(ix, iy, 44, 22, 6, with_alpha(TEXT, a * 200 / 255));
  rrect_round(ix + 2, iy + 2, 40, 18, 5, with_alpha(mix_col(SURF2, RGBA(0, 0, 0, 255), 0.35f), a));
  rrect_round(ix + 45, iy + 7, 4, 8, 2, with_alpha(TEXT, a * 200 / 255));
  float br = 0.6f + 0.4f * wave(0.09f, 0);
  rrect_round(ix + 5, iy + 5, 9, 12, 3, with_alpha(warm, (int)(a * br)));
  char t[48];
  snprintf(t, sizeof t, "Battery low \u00b7 %d%%", batt_pc);
  title_center(W / 2, by + 84, with_alpha(TEXT, a), 24, t);
  text_center(W / 2, by + 114, with_alpha(mix_col(TEXT, SURF2, 0.35f), a), 16, eco_on ? "Plug the Vita in soon to keep going." : "Plug it in soon, or turn on Battery saver in Settings.");
  // (the time it stays, a thin accent line running down)
  float left = 1 - run(batt_at, 420);
  SOFT(1);
  if (left > 0) rrect_round(bx + 40, by + bh - 22, (bw - 80) * left, 4, 2, with_alpha(ACC, a * 200 / 255));
}
// (the small buttons' pop: further down, with the icons they're used on)
static float pop_sc_at(unsigned at);
static float pop_sc(int id);
static void pop_hit(int id);
static void pop_ring_at(unsigned at, float cx, float cy, float r, unsigned c);
static void pop_ring(int id, float cx, float cy, float r, unsigned c);

typedef struct { char path[16][512]; unsigned char locked[16]; int n; } Vaults;
static void vaults_look(Vaults *v) {
  v->n = 0;
  static const char *bases[] = {"ux0:data/LewdVault", "uma0:data/LewdVault", "imc0:data/LewdVault", "ux0:LewdVault", "ux0:data/Image Vault data"};
  for (size_t b = 0; b < sizeof bases / sizeof *bases && v->n < 16; b++) {
    if (lv_is_vault(bases[b])) { snprintf(v->path[v->n++], 512, "%s", bases[b]); continue; }
    DIR *d = opendir(bases[b]);
    if (!d) continue;
    struct dirent *e;
    while ((e = readdir(d)) && v->n < 16) {
      if (e->d_name[0] == '.') continue;
      char p[512];
      snprintf(p, sizeof p, "%s/%s", bases[b], e->d_name);
      if (lv_is_vault(p)) snprintf(v->path[v->n++], 512, "%s", p);
    }
    closedir(d);
  }
  for (int k = 0; k < v->n; k++) v->locked[k] = lv_is_untraceable(v->path[k]) != 0;
}
static void vaults_are(const Vaults *v) {
  memcpy(found, v->path, sizeof found); memcpy(found_locked, v->locked, sizeof found_locked);
  nfound = v->n;
  if (pick_sel >= nfound) pick_sel = nfound ? nfound - 1 : 0;
}
static int vault_locked(const char *path) { // (as it was found; the card's asked only for one that wasn't)
  for (int k = 0; k < nfound; k++) if (!strcmp(found[k], path)) return found_locked[k];
  return lv_is_untraceable(path) != 0;
}
static Vaults vaults_new;
static volatile int vaults_st; // (1 being looked for, 2 there: vaults_new)
static int vaults_loud, vaults_again;  // (asked for with a button: said when there's still none; asked for while the last look was going on)
static void find_vaults(void) { static Vaults v; vaults_look(&v); vaults_are(&v); } // (as the app starts: here and now)
static void *vaults_main(void *arg) { (void)arg; vaults_look(&vaults_new); flag_set(vaults_st, 2); return NULL; }
// (from then on beside the drawing thread, 50 ms and more: the list there is stays till the new one's there)
static void find_vaults_soon(int loud) {
  vaults_loud |= loud;
  if (vaults_st) { vaults_again = 1; return; }
  vaults_st = 1;
  if (!aside(vaults_main, NULL, 32)) { vaults_look(&vaults_new); vaults_st = 2; }
}
static void vaults_take(void) { // (each frame)
  if (vaults_st != 2 || flag_get(vaults_st) != 2) return;
  vaults_are(&vaults_new);
  vaults_st = 0;
  if (vaults_again) { vaults_again = 0; find_vaults_soon(0); return; }
  if (vaults_loud && !nfound) say("Still no vault in ux0:data/LewdVault/");
  vaults_loud = 0;
}

static unsigned acc_theme; // (the theme's accent: where the picture's colour goes back to)
static unsigned acc_goal;  // (where the accent is, or is on its way to: for pictures made in its colour)
static void apply_theme_base(void);
// (a theme or a background chosen comes in over a quarter of a second: every colour on its way there from what it was)
static unsigned *const TH_COL[8] = {&ACC, &ACC2, &BG, &SURF, &SURF2, &TEXT, &DIM, &FAINT};
static unsigned th_was[8], th_to[8], th_at;
static void theme_on(void) { // (each frame, before anything's drawn)
  if (!th_at) return;
  const float u = cv_soft(run(th_at, 16));
  for (int k = cfg.accpic ? 1 : 0; k < 8; k++) *TH_COL[k] = u >= 1 ? th_to[k] : mix_col(th_was[k], th_to[k], u) | 0xFF000000u; // (an accent taken from the picture goes its own way: accent.c)
  vita2d_set_clear_color(BG);
  if (u >= 1) th_at = 0;
}
static void apply_theme(void) {
  for (int k = 0; k < 8; k++) th_was[k] = *TH_COL[k];
  apply_theme_base();
  if (cfg.eco) { // (the battery saver on: the accent a little greener and calmer, so it shows at a glance)
    const unsigned LEAF = RGBA(120, 200, 150, 255);
    ACC = mix_col(ACC, LEAF, 0.3f); ACC2 = mix_col(ACC2, LEAF, 0.3f);
  }
  acc_theme = ACC;
  if (!cfg.accpic) acc_goal = ACC;
  if (drawn_no < 30 || lean()) { th_at = 0; return; } // (as the app starts: at once)
  for (int k = 0; k < 8; k++) { th_to[k] = *TH_COL[k]; *TH_COL[k] = th_was[k]; }
  vita2d_set_clear_color(BG);
  th_at = now_at();
}
static void apply_theme_base(void) {
  int b = cfg.bgstyle >= 0 && cfg.bgstyle < 4 ? cfg.bgstyle : 0;
  BG = BGS[b].bg; SURF = BGS[b].surf; SURF2 = BGS[b].surf2; TEXT = BGS[b].text; DIM = BGS[b].dim; FAINT = BGS[b].faint;
  vita2d_set_clear_color(BG);
  // the accent: the one chosen in Settings, else the vault's own theme (as the PC and the phones show it)
  if (cfg.theme == NTHEMES + 1) {
    // the custom colour, and a second one a little round the wheel for the gradients
    ACC = hsv(cfg.acc_h, cfg.acc_s / 100.f, cfg.acc_v / 100.f);
    ACC2 = hsv(cfg.acc_h + 40, cfg.acc_s / 100.f * 0.9f, fminf(1, cfg.acc_v / 100.f + 0.05f));
    return;
  }
  if (cfg.theme > 0 && cfg.theme <= NTHEMES) { ACC = THEMES[cfg.theme - 1].a; ACC2 = THEMES[cfg.theme - 1].b; return; }
  for (size_t k = 0; k < sizeof THEMES / sizeof *THEMES; k++)
    if (!strcmp(THEMES[k].name, vault.theme)) { ACC = THEMES[k].a; ACC2 = THEMES[k].b; return; }
  ACC = THEMES[0].a; ACC2 = THEMES[0].b;
}

static int sel;
