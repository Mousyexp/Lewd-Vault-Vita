// The Google Drive page (core/drive.c does the work): the key, put in from a phone or PC (the page that wifi.c serves) or typed;
// signing in with a code; how the last sync went, and one under way; and a vault fetched from Drive onto a Vita that has none.
// Compiled inside main.c.

static int drive_return;      // (the screen to go back to)
static int drive_sel;
static int drive_was;         // (the state last frame: a sync just ended is noticed once)
static int drive_fetching;    // (a sync into a new folder from the picker)
static char drive_fetch_root[512];
static int drive_keying;      // (another key is being put in)
static int drive_by_phone;    // (this one came from the page: it's served until its sign-in is over)
static int drive_later;       // (what the sync asks: not now)

static void open_drive(int from) {
  if (decoy_session) { sfx_nope(); say("Not available"); return; } // (it knows of the real vault)
  sfx(SFX_OPEN);
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  drive_return = from;
  drive_sel = drive_keying = drive_by_phone = drive_later = 0;
  if (!wf_run) wf_words(wf_last, sizeof wf_last, "");
  screen = S_DRIVE;
}

// (the page's buttons are the vault picker's 3D ones (ob_press3d), one ObBtn each in the order drawn;
//  ✕ presses the chosen one, which then counts once its press has played out)
static ObBtn drv_btns[6]; static int drv_nb, drv_cross;
static int drive_button(int x, int y, int w, const char *label, int on, int primary, const char *ic) {
  ObBtn *b = &drv_btns[drv_nb < 5 ? drv_nb : 5]; drv_nb++;
  if (on && drv_cross) { ob_btn_kick(b); drv_cross = 0; }
  float fy;
  int fired = ob_press3d(b, x, y, w, 44, primary ? 1 : on ? 2 : 0, 255, on, &fy);
  unsigned fg = primary ? RGBA(20, 12, 16, 255) : TEXT;
  // (the icon just before the label, the pair centred together)
  float tw = text_w(17, label), lx = x + w / 2 + (ic ? 15 : 0);
  if (ic) icon(ic, lx - tw / 2 - 18, fy + 22, primary ? fg : on ? ACC : DIM);
  text_center(lx, fy + 29, fg, 17, label);
  return fired;
}

// ---------- the key ----------
// (typed: what was is offered again when there's something wrong with it. It's written to the card: on a thread of its own)
static char drive_typed[2][200];
static int drive_ask_secret;            // (the Client ID typed: the secret next)
static volatile int drive_key_st;       // (1: it's being looked at; 2: it's kept; 3: there's something wrong)
static const char *volatile drive_key_why;
static void *drive_key_main(void *arg) {
  char *t = arg;
  drive_key_why = drive_key_from(t);
  memset(t, 0, strlen(t));
  free(t);
  flag_set(drive_key_st, drive_key_why ? 3 : 2);
  return NULL;
}
static void drive_key_typed(int k, const char *s) { // (0: its ID; 1: its secret, and there it goes)
  snprintf(drive_typed[k], sizeof drive_typed[k], "%s", s);
  if (!k) { drive_ask_secret = 1; return; }
  char *t = malloc(sizeof drive_typed + 2);
  if (!t || drive_key_st == 1) { free(t); return; }
  snprintf(t, sizeof drive_typed + 2, "%s\n%s", drive_typed[0], drive_typed[1]);
  drive_key_st = 1;
  if (!aside(drive_key_main, t, 64)) { memset(t, 0, sizeof drive_typed); free(t); drive_key_st = 0; no_memory(); }
}
// The page that takes it is served while it's asked for here; and, when it came that way, till its sign-in is over, which shows there too
static void drive_serve(int part) {
  static unsigned in_at;
  if (flag_get(drive_key_st) > 1) {
    const int kept = drive_key_st == 2;
    drive_key_st = 0;
    if (kept) { memset(drive_typed, 0, sizeof drive_typed); drive_keying = 0; sfx(SFX_DONE); drive_sign_in(); }
    else { sfx(SFX_ERROR); say(drive_key_why); }
  }
  if (wf_run && wf_for == WF_KEY && flag_get(wf_drive_key)) {
    if (drive.state == DRV_CODE) drive_cancel(); // (the sign-in with the one before)
    else if (drive.state != DRV_SYNCING) { drive_by_phone = 1; drive_keying = 0; sfx(SFX_DONE); drive_sign_in(); flag_set(wf_drive_key, 0); }
  }
  if (part != 4) in_at = 0; else if (!in_at) in_at = now_at();
  if (part == 0) { if (!wf_run && !wf_last[0]) wf_start(WF_KEY); }
  else if (wf_run && wf_for == WF_KEY && !(drive_by_phone && (part != 4 || frame_no - in_at < 15 * 60))) { wf_leave(); drive_by_phone = 0; }
}
static void drive_key_part(unsigned came, const char *message) {
  char url[64], code[8], full[90], last[sizeof wf_last], b[120];
  wf_words(last, sizeof last, wf_last);
  wf_words(code, sizeof code, wf_code);
  snprintf(url, sizeof url, "http://%s:%d", wf_ip, WF_PORT);
  snprintf(full, sizeof full, "%s/?code=%s", url, code); // (scanned, it needn't be typed)
  const int qr = wf_ip[0] && wf_run && code[0], guest = wf_guest(), x = qr ? 356 : 20, cw = W - x - 20, lx = x + 22;
  if (qr) wf_scan_card(full, came + 4);
  {
    const float e = cv_out3(run(came + 8, 18));
    GROUP((1 - e) * 40, 0, 1, 0, 0, e);
    ob_glass(x, 92, cw, 316, 24, 255);
    title(lx, 130, TEXT, 23, drive_keying ? "Another key" : "It needs a key of your own");
    int y = text_wrap(lx, 158, DIM, 16, "Google wants to see one before an app may use your Drive. It's free, you make it once, and it lets nobody else in. "
                                        "This Vita has a page with the steps, for your phone or PC.", cw - 44, 22) + 12;
    if (qr) {
      text(lx, y, TEXT, 16, "Scan the code, or open this on the same Wi-Fi. A PC is easiest:");
      wf_address(url, lx, y + 14);
      wf_code_pill("It asks for", lx, y + 76, came + 16);
      if (guest) { icon("check", lx + 10, y + 130, RGBA(111, 227, 167, 255)); text(lx + 30, y + 136, TEXT, 15, "Go on there: it takes you through it, step by step."); }
      else if (message[0] && drive.state == DRV_IDLE) { icon("info", lx + 10, y + 130, ACC2); text_wrap(lx + 30, y + 136, ACC2, 15, message, cw - 70, 19); } // (what's wrong with google.txt)
    } else {
      icon("wifi", lx + 10, y + 10, ACC2);
      text_fit(lx + 30, y + 16, ACC2, 17, wf_offline() ? "Not connected: turn on Wi-Fi in the Vita's settings" : wf_run || !last[0] ? "One moment\xe2\x80\xa6" : last, cw - 70);
    }
  }
  if (drive_button(20, 418, 240, drive_key_st == 1 ? "One moment\xe2\x80\xa6" : "Type it here instead", 1, 0, "key") && !ime_open && drive_key_st != 1)
    ime_start(7, "Client ID (\xe2\x80\xa6.apps.googleusercontent.com)", drive_typed[0], 0);
  if (drive_keying) { snprintf(b, sizeof b, "Now: %.14s\xe2\x80\xa6", drive_key_id()); text(280, 446, FAINT, 14, b); }
}

// ---------- signed in: how it stands, and what to do ----------
// ("2026-12-27 14:32" as it's said)
static void drive_when(const char *at, char *o, size_t cap) {
  static const char *const M[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int y = 0, m = 0, d = 0, h = 0, mi = 0;
  if (sscanf(at, "%d-%d-%d %d:%d", &y, &m, &d, &h, &mi) != 5 || m < 1 || m > 12) { snprintf(o, cap, "%s", at); return; }
  struct tm l;
  char day[2][12];
  for (int k = 0; k < 2; k++) { lv_local_tm(time(NULL) - k * 86400, &l); strftime(day[k], sizeof day[k], "%Y-%m-%d", &l); }
  if (!strncmp(at, day[0], 10)) snprintf(o, cap, "today, %02d:%02d", h, mi);
  else if (!strncmp(at, day[1], 10)) snprintf(o, cap, "yesterday, %02d:%02d", h, mi);
  else snprintf(o, cap, "%d %s, %02d:%02d", d, M[m - 1], h, mi);
}
static void drive_card_head(int x, int y, const char *ic, unsigned col, const char *head, const char *sub, int w) {
  circle(x + 24, y, 24, with_alpha(col, 44));
  icon_sc(ic, x + 24, y, 1.15f, col);
  title_fit(x + 62, y - 2, TEXT, 23, head, w - 62);
  text_fit(x + 62, y + 21, DIM, 15, sub, w - 62);
}
static void drive_home(unsigned came, const char *message) {
  enum { B_SYNC, B_AUTO, B_KEY, B_OUT, B_YES, B_NO };
  const char *const folder = drive_folder_of_vault();
  const int failed = drive.state == DRV_FAILED && !drive.signing, asks = failed && drive.ask && !drive_later;
  static int asked, wants; static unsigned wants_at; // (wants: a sync to begin as soon as the favourites' is over)
  if (wants && (sync_begin(vault.root, folder, wants) == 0 || frame_no - wants_at > 20 * 60)) wants = 0;
  if (asks && !asked) drive_sel = B_NO; // (nothing's done by a ✕ too many)
  asked = asks;
  if (!asks && drive_sel > B_OUT) drive_sel = B_SYNC;
  // (what's been in step, and when: this vault's, or, from before that was noted, the last one's)
  char root[600], at[24] = "", when[40], sub[120], b[160];
  if (drive_last_sync()[0]) { if (!drive_goes_with(folder, root, sizeof root, at)) snprintf(at, sizeof at, "%.19s", drive_last_sync()); else if (strcmp(root, vault.root)) at[0] = 0; }
  drive_when(at, when, sizeof when);
  if (at[0]) snprintf(sub, sizeof sub, "Last in step %s", when); else snprintf(sub, sizeof sub, "Nothing is deleted the first time");
  #define DR_IN(d) cv_out3(run(came + (d), 18))
  {
    GROUP((1 - DR_IN(0)) * 36, 0, 1, 0, 0, DR_IN(0));
    ob_glass(20, 92, 480, 148, 24, 255);
    if (asks) drive_card_head(38, 132, "info", ACC2, "It needs your answer", sub, 440);
    else if (failed) drive_card_head(38, 132, "xmark", ACC2, "The last sync didn't finish", sub, 440);
    else if (at[0]) drive_card_head(38, 132, changed_at ? "refresh" : "check", changed_at ? ACC : RGBA(111, 227, 167, 255), changed_at ? "Something new to sync" : "In step", sub, 440);
    else drive_card_head(38, 132, "cloud", ACC, "Not synced yet", sub, 440);
    if (wants) text(40, 188, DIM, 15, "One moment: the favourites are being synced");
    else if (message[0] && !asks) text_wrap(40, 188, failed ? ACC2 : DIM, 15, message, 440, 20);
    else { snprintf(b, sizeof b, "With “%s” in your Google Drive", folder); text_fit(40, 188, FAINT, 15, b, 440); }
  }
  int go = -1;
  {
    GROUP((1 - DR_IN(3)) * 36, 0, 1, 0, 0, DR_IN(3));
    if (drive_button(20, 254, 480, "Sync now", drive_sel == B_SYNC, !asks, "refresh")) go = B_SYNC;
    // (by itself: a switch)
    const int on = drive_sel == B_AUTO;
    ob_glass(20, 314, 480, 56, 16, 255);
    if (on) focus_ring_round(20, 314, 480, 56, 16);
    text(38, 338, TEXT, 17, "Sync by itself");
    text_fit(38, 358, FAINT, 13, aut.off && cfg.dauto ? "It waits: sync it once yourself first" : "Soon after a change, and every 20 minutes or so", 370);
    pill_switch(9, 426, 327, 54, 30, cfg.dauto);
    if ((on && drv_cross) || hit(20, 314, 480, 56)) { in.tap = drv_cross = 0; drive_sel = go = B_AUTO; }
    if (drive_button(20, 384, 235, "Change the key", drive_sel == B_KEY, 0, "key")) go = B_KEY;
    if (drive_button(265, 384, 235, "Sign out", drive_sel == B_OUT, 0, "signout")) go = B_OUT;
  }
  {
    GROUP((1 - DR_IN(6)) * 36, 0, 1, 0, 0, DR_IN(6));
    const int x = 514, w = W - 20 - x, lx = x + 20;
    ob_glass(x, 92, w, 336, 24, 255);
    static DriveFail f[DRIVE_FAILS]; static int nf; static unsigned seen;
    if (fresh(&seen) || every(30)) nf = drive_fails(f);
    if (asks) {
      const int put = drive.ask == 3;
      title(lx, 130, TEXT, 21, put ? "Put the two together?" : "Delete them too?");
      const int y = text_wrap(lx, 162, DIM, 16, message, w - 40, 22);
      text_wrap(lx, y + 10, FAINT, 14, put ? "Every item of both is kept, in both." : drive.ask == 2 ? "Google Drive keeps them in its trash for 30 days." :
                "They go to this vault's trash folder on the card.", w - 40, 19);
      if (drive_button(lx, 316, w - 40, put ? "Put them together" : "Yes, delete them", drive_sel == B_YES, 0, put ? "check" : "trash")) go = B_YES;
      if (drive_button(lx, 370, w - 40, "Not now", drive_sel == B_NO, 1, NULL)) go = B_NO;
    } else if (nf) {
      title(lx, 130, TEXT, 21, "What didn't go through");
      for (int k = 0; k < nf && k < DRIVE_FAILS; k++) {
        const char *nm = strrchr(f[k].path, '/');
        text_fit(lx, 164 + k * 43, TEXT, 15, nm ? nm + 1 : f[k].path, w - 40);
        text_fit(lx, 182 + k * 43, FAINT, 13, f[k].why, w - 40);
      }
    } else {
      static const struct { const char *ic, *a, *b; } S[] = {
        {"refresh", "Both ways", "What's new, changed or deleted goes across"},
        {"layers", "Changed on both?", "Put together, detail by detail"},
        {"check", "Nothing gets lost", "Drive keeps what's deleted in its trash for 30 days"},
        {"play", "Meanwhile", "You can go on using the app"},
      };
      title(lx, 130, TEXT, 21, "How it works");
      for (int k = 0; k < 4; k++) {
        const int y = 172 + k * 64;
        icon(S[k].ic, lx + 11, y, ACC);
        text(lx + 36, y - 2, TEXT, 16, S[k].a);
        text_wrap(lx + 36, y + 17, FAINT, 13, S[k].b, w - 72, 17);
      }
    }
  }
  #undef DR_IN
  const unsigned d = in.pressed;
  int s = drive_sel;
  if (d & SCE_CTRL_DOWN) s = s == B_SYNC ? B_AUTO : s == B_AUTO ? B_KEY : s == B_YES ? B_NO : s;
  if (d & SCE_CTRL_UP) s = s == B_AUTO ? B_SYNC : s == B_KEY || s == B_OUT ? B_AUTO : s == B_NO ? B_YES : s;
  if (d & SCE_CTRL_RIGHT) s = s == B_KEY ? B_OUT : asks && s <= B_OUT ? B_NO : s;
  if (d & SCE_CTRL_LEFT) s = s == B_OUT ? B_KEY : s > B_OUT ? B_SYNC : s;
  if (s != drive_sel) { drive_sel = s; sfx(SFX_TICK); }
  switch (go) {
    case B_YES: case B_SYNC:
      undo_commit();
      sfx(SFX_START);
      drive_later = 0;
      wants = DRIVE_MAKE | (go == B_YES ? DRIVE_SURE : 0);
      wants_at = now_at();
      if (sync_begin(vault.root, folder, wants) == 0) wants = 0;
      break;
    case B_NO: sfx(SFX_CLOSE); drive_later = 1; break;
    case B_AUTO: cfg.dauto = !cfg.dauto; sfx_toggle(cfg.dauto); cfg_save(); if (cfg.dauto) synced_soon(); break;
    case B_KEY: sfx(SFX_OPEN); wf_words(wf_last, sizeof wf_last, ""); drive_keying = 1; break;
    case B_OUT: sfx(SFX_CLOSE); drive_sign_out(); drive_sel = 0; break;
  }
}

static void draw_drive(void) {
  // (styled as the vault picker: its sliding stripes, Settings's title, glass cards, 3D buttons)
  pk_stripes(pk_t(), 255);
  page_title(30, 66, "Google Drive", 9, 0, 255);
  // (what the page is about goes over into what comes next: the key, the code, a sync)
  static unsigned seen, came; static int part_was; static vita2d_texture *was;
  const int now = flag_get(drive.state);
  const int part = now == DRV_CODE ? 1 : now == DRV_SYNCING ? 2 : !drive_has_key() || drive_keying ? 0 : !drive_signed_in() ? 3 : 4;
  if (fresh(&seen)) { came = now_at(); part_was = part; was = NULL; }
  else if (part != part_was) { was = grab_rows(88, H - 76); part_was = part; came = now_at(); }
  old_part(&was, run(came, 20), -50, 0, 88, W, H - 164);
  #define DR_IN(d) cv_out3(run(came + (d), 18))
  #define DR_PART(d) GROUP((1 - DR_IN(d)) * 36, 0, 1, 0, 0, DR_IN(d))
  drv_nb = 0; drv_cross = (in.pressed & SCE_CTRL_CROSS) && !ime_open; in.pressed &= ~SCE_CTRL_CROSS;
  static char message[sizeof drive.message], file[sizeof drive.file];
  const int told = drive_said(message, file); // (after its state: what was said before that is in it)
  // a sync that just ended: a vault fetched from the picker is opened
  if (told && drive_was == DRV_SYNCING && !drive.signing && (now == DRV_DONE || now == DRV_FAILED)) {
    if (drive_fetching || loaded_vault) sfx(now == DRV_DONE ? SFX_DONE : SFX_ERROR);
    const int fetched = drive_fetching;
    drive_fetching = 0;
    if (fetched && lv_is_vault(drive_fetch_root)) { find_vaults_soon(0); say(message); open_vault(drive_fetch_root); drive_was = now; return; }
  }
  if (drive_was == DRV_CODE && now == DRV_DONE) sfx(SFX_DONE);
  if (told) drive_was = now;
  if (drive_ask_secret && !ime_open) { drive_ask_secret = 0; ime_start(8, "Client secret", drive_typed[1], 0); }
  drive_serve(part);
  int back = 1; // (○ goes back)

  if (part == 0) {
    drive_key_part(came, message);
    if (drive_keying && (in.pressed & SCE_CTRL_CIRCLE)) { drive_keying = 0; sfx(SFX_BACK); in.pressed &= ~SCE_CTRL_CIRCLE; }
  } else if (part == 1) {
    // ---- signing in: the QR code and the code ----
    char url[160], b[80];
    snprintf(url, sizeof url, "%s", drive.url[0] ? drive.url : "https://www.google.com/device");
    wf_scan_card(url, came);
    const int x = 378;
    {
      DR_PART(4);
      ob_glass(356, 92, W - 376, 316, 24, 255);
      text(x, 130, DIM, 17, "On your phone, scan the code, or open");
      text_fit(x, 156, ACC, 18, strncmp(url, "https://", 8) ? url : url + 8, W - x - 44);
      text(x, 186, DIM, 17, "Then type this code and allow it:");
      code_text(came + 12, x, 250, TEXT, 54, drive.user_code);
      int64_t left = (int64_t)(drive.code_until - sceKernelGetProcessTimeWide()) / 1000000;
      if (left < 0) left = 0;
      snprintf(b, sizeof b, "%lld:%02lld", (long long)(left / 60), (long long)(left % 60));
      text(x, 292, FAINT, 15, "Waiting for the phone…  the code lasts");
      roll_text(key_of(50, 1, 1), x + text_w(15, "Waiting for the phone…  the code lasts "), 292, left < 60 ? ACC2 : FAINT, 15, b, 0);
      text_fit(x, 316, FAINT, 15, drive_by_phone ? "The page that's open on your phone or PC has it too, to copy." : "It only reaches the files that Lewd Vault made in your Drive.", W - x - 44);
      if (drive_button(x, 346, 200, "Stop", 1, 0, "stopc") || (in.pressed & SCE_CTRL_CIRCLE)) drive_cancel();
    }
    back = 0;
  } else if (part == 2) {
    // ---- busy: asking for a code, or a sync ----
    DR_PART(0);
    ob_glass(20, 92, W - 40, drive.signing ? 72 : 216, 24, 255);
    spinner(54, 128, 13);
    text_fit(82, 135, TEXT, 20, message, W - 130);
    if (!drive.signing) {
      const int64_t big = drive.all;
      const float part_of = big > 0 ? cv_01((drive.at + drive.frac * drive.n) / (float)big) : 0; // (of the big file on its way)
      float f = drive.total ? fminf(1, (drive.done + part_of) / (float)drive.total) : 0;
      pill_progress(40, 164, W - 80, 20, f, 255);
      char b[200];
      snprintf(b, sizeof b, "%d of %d  ·  %d up  ·  %d down%s", drive.done, drive.total, drive.up, drive.down, drive.failed ? "  ·  some failed" : "");
      roll_text(key_of(50, 2, 1), 40, 214, DIM, 16, b, 0);
      if (drive.bytes_left > 0) { snprintf(b, sizeof b, "%lld MB to go", (long long)(drive.bytes_left >> 20)); roll_text(key_of(50, 3, 1), W - 40, 214, FAINT, 15, b, 1); }
      const int fw = big > 0 ? W - 150 : W - 80;
      text_fit(40, 242, FAINT, 14, file, fw);
      if (big > 0) { snprintf(b, sizeof b, "%d%%", (int)(part_of * 100)); roll_text(key_of(50, 4, 1), 40 + fminf(text_w(14, file), fw) + 14, 242, DIM, 14, b, 0); }
      text(40, 284, FAINT, 15, drive_fetching ? "Keep the Vita awake and on Wi-Fi. If it's cut off, it goes on from there the next time."
                                              : "You can use the app meanwhile: ○ goes back, and it syncs on. If it's cut off, it goes on from there.");
    }
    if (drive_button(20, drive.signing ? 184 : 328, 200, "Stop", 1, 0, "stopc") || ((in.pressed & SCE_CTRL_CIRCLE) && (drive.signing || drive_fetching))) { drive_cancel(); say("Stopping…"); }
    back = !drive.signing && !drive_fetching;
  } else if (part == 3) {
    // ---- signed out ----
    DR_PART(0);
    ob_glass(20, 92, W - 40, 128, 24, 255);
    drive_card_head(38, 132, "phone", ACC, "Sign in to Google Drive", "Once: the Vita shows a code, and you allow it on your phone or PC.", W - 80);
    if (message[0]) text_wrap(40, 184, now == DRV_FAILED ? ACC2 : FAINT, 15, message, W - 80, 20);
    if (drive_button(20, 236, 300, "Sign in with your phone", drive_sel == 0, 1, "phone")) { sfx(SFX_OPEN); drive_sign_in(); }
    if (drive_button(20, 298, 300, "Change the key", drive_sel == 1, 0, "key")) { sfx(SFX_OPEN); wf_words(wf_last, sizeof wf_last, ""); drive_keying = 1; }
    if (drive_sel > 1) drive_sel = 0;
    if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) { drive_sel = !drive_sel; sfx(SFX_TICK); }
  } else if (drive_return != S_PICK && loaded_vault) {
    drive_home(came, message);
  } else {
    // ---- from the picker: a vault from Drive ----
    static const char *const F[2] = {"Lewd Vault", "Lewd Vault (encrypted)"}, *const L[3] = {"Get “Lewd Vault” from Drive", "Get “Lewd Vault (encrypted)”", "Sign out"}, *const I[3] = {"cloud", "lock", "signout"};
    DR_PART(0);
    ob_glass(20, 92, W - 40, 128, 24, 255);
    drive_card_head(38, 132, "cloud", ACC, "A vault from Google Drive", "It becomes a new vault on this Vita, and stays in step with your PC's.", W - 80);
    if (message[0]) text_wrap(40, 184, now == DRV_FAILED ? ACC2 : FAINT, 15, message, W - 80, 20);
    int go = -1;
    for (int k = 0; k < 3; k++) if (drive_button(20, 236 + k * 62, 440, L[k], drive_sel == k, k == 0, I[k])) go = drive_sel = k;
    if (drive_sel > 2) drive_sel = 0;
    if (in.pressed & SCE_CTRL_DOWN) { drive_sel = (drive_sel + 1) % 3; sfx(SFX_TICK); }
    if (in.pressed & SCE_CTRL_UP) { drive_sel = (drive_sel + 2) % 3; sfx(SFX_TICK); }
    if (go == 2) { sfx(SFX_CLOSE); drive_sign_out(); drive_sel = 0; }
    else if (go >= 0) {
      snprintf(drive_fetch_root, sizeof drive_fetch_root, "ux0:data/LewdVault/%s (Drive)", go == 0 ? "Lewd Vault" : "Encrypted vault");
      drive_fetching = 1;
      sfx(SFX_START);
      if (sync_begin(drive_fetch_root, F[go], 0) != 0) { drive_fetching = 0; say("Google Drive is busy: in a moment"); }
    }
  }
  const int bar = loaded_vault && drive_return != S_PICK;
  if (back && !bar) { // (○ back, as the picker shows its buttons)
    int bw = text_w(15, "Back");
    text(W - 40 - bw, H - 30, DIM, 15, "Back");
    pad_badge(W - 40 - bw - 18, H - 35, 11, PB_CIRCLE, 255);
  }
  if (back && (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); screen = drive_return; if (screen == S_PICK) find_vaults_soon(0); }
  in.pressed &= ~SCE_CTRL_CIRCLE;
  if (bar) draw_bar();
  #undef DR_IN
  #undef DR_PART
}
