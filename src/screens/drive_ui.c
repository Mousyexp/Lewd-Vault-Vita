// The Google Drive screen (drive.c does the work): the key, signing in with a QR code, a sync with its
// progress, and a vault fetched from Drive onto a Vita that has none. Compiled inside main.c.
#include "../third_party/qrcodegen.h"

static int drive_return;      // (the screen to go back to)
static int drive_sel;
static int drive_was;         // (the state last frame: a sync just ended is noticed once)
static int drive_fetching;    // (a sync into a new folder from the picker)
static char drive_fetch_root[512];
static char drive_new_id[200];
static int drive_ask_secret;  // (the Client ID typed: the secret next)

static void open_drive(int from) {
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  drive_return = from;
  drive_sel = 0;
  screen = S_DRIVE;
}
static const char *drive_folder_of_vault(void) { return vault.untraceable ? "Lewd Vault (encrypted)" : "Lewd Vault"; }

// The QR code, made once per address, in the app's colours: rounded modules of deep plum on a blush
// card, the three corner marks as rounded squares in a deep shade of the accent, a heart in the middle.
// It's made with high error correction, so the few modules under the heart are read back; and it stays
// dark on light with plenty of contrast, so a phone reads it as it would a plain one.
static float qr_box(float px, float py, float cx, float cy, float h, float r) { // (a rounded square's distance)
  float dx = fmaxf(fabsf(px - cx) - (h - r), 0), dy = fmaxf(fabsf(py - cy) - (h - r), 0);
  return sqrtf(dx * dx + dy * dy) - r;
}
static float qr_cov(float d) { return fminf(1, fmaxf(0, 0.5f - d)); }
static void draw_qr(const char *text, int x, int y, int size) {
  static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  static char made[160];
  static unsigned made_acc;
  static int ok, n, hole;
  static vita2d_texture *qt;
  const unsigned BGQ = RGBA(255, 240, 246, 255);
  if (strcmp(made, text) || made_acc != ACC) {
    uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    ok = qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_HIGH, 1, 10, qrcodegen_Mask_AUTO, true);
    snprintf(made, sizeof made, "%s", text); made_acc = ACC;
    if (qt) { free_later(qt); qt = NULL; }
    if (ok) {
      n = qrcodegen_getSize(qr);
      hole = n >= 29 ? 2 : 1; // (the heart's square, in modules either side of the middle: 3% of the code or less)
      const int S = 8, N = n * S;
      qt = tex_new(N, N);
      if (qt) {
        uint8_t *d = vita2d_texture_get_datap(qt);
        unsigned st = vita2d_texture_get_stride(qt);
        unsigned fg = RGBA(58, 18, 40, 255), fc = mix_col(with_alpha(ACC, 255), RGBA(40, 10, 25, 255), 0.6f);
        int mid = n / 2;
        for (int py = 0; py < N; py++)
          for (int px = 0; px < N; px++) {
            int c = px / S, r = py / S;
            float fx = px + 0.5f, fy = py + 0.5f, cov = 0; unsigned col = fg;
            int ox = c < 7 ? 0 : c >= n - 7 ? n - 7 : -1, oy = r < 7 ? 0 : r >= n - 7 ? n - 7 : -1;
            if (ox >= 0 && oy >= 0 && !(ox && oy)) { // (a corner mark: a rounded ring and a rounded eye)
              float cx = (ox + 3.5f) * S, cy = (oy + 3.5f) * S;
              float ring = fminf(qr_cov(qr_box(fx, fy, cx, cy, 3.5f * S, 2.0f * S)), 1 - qr_cov(qr_box(fx, fy, cx, cy, 2.5f * S, 1.3f * S)));
              cov = fmaxf(ring, qr_cov(qr_box(fx, fy, cx, cy, 1.5f * S, 0.8f * S)));
              col = fc;
            } else if (abs(c - mid) <= hole && abs(r - mid) <= hole) cov = 0; // (under the heart)
            else if (qrcodegen_getModule(qr, c, r)) cov = qr_cov(qr_box(fx, fy, c * S + S / 2.0f, r * S + S / 2.0f, 0.5f * S, 0.32f * S));
            unsigned o = mix_col(BGQ, col, cov);
            uint8_t *q = d + py * st + px * 4;
            q[0] = o & 255; q[1] = (o >> 8) & 255; q[2] = (o >> 16) & 255; q[3] = 255;
          }
        vita2d_texture_set_filters(qt, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
      }
    }
  }
  if (!ok) return;
  float m = size / (float)(n + 6); // (3 modules of the card's blush on each side)
  rrect(x, y + 2, size, size, 18, RGBA(0, 0, 0, 60));
  rrect(x, y, size, size, 18, BGQ);
  if (qt) vita2d_draw_texture_scale(qt, x + 3 * m, y + 3 * m, m / 8, m / 8);
  else
    for (int r = 0; r < n; r++)
      for (int c = 0; c < n; c++)
        if (qrcodegen_getModule(qr, c, r)) vita2d_draw_rectangle(x + (c + 3) * m, y + (r + 3) * m, m, m, RGBA(58, 18, 40, 255));
  float hx = x + 3 * m + (n / 2 + 0.5f) * m, hy = y + 3 * m + (n / 2 + 0.5f) * m, hr = (hole + 0.5f) * m;
  heart(hx, hy + hr * 0.08f, hr * 1.05f, BGQ);
  heart(hx, hy + hr * 0.08f, hr * 0.82f, with_alpha(ACC, 255));
}

// After a sync of the open vault: Drive's copies folded in and the vault read again.
static void reopen_after_sync(void) {
  uint8_t key[32];
  int has = vault.has_key;
  memcpy(key, vault.key, 32);
  char root[512];
  snprintf(root, sizeof root, "%s", vault.root);
  vault.views_dirty = 0; // (written before the sync; Drive's may be newer now)
  const int untraceable = vault.untraceable;
  close_vault();
  pthread_mutex_lock(&vmx);
  lv_vault_name(&vault, root, untraceable);
  if (has) { memcpy(vault.key, key, 32); vault.has_key = 1; }
  pthread_mutex_unlock(&vmx);
  memset(key, 0, sizeof key);
  load_first = LOAD_FOLD;
  load_state = 0;
  screen = S_UNLOCKING;
}

// (the page's buttons are the vault picker's 3D ones (ob_press3d), one ObBtn each in the order drawn;
//  ✕ presses the chosen one, which then counts once its press has played out)
static ObBtn drv_btns[6]; static int drv_nb, drv_cross;
static int drive_button(int x, int y, int w, const char *label, int on, int primary, const char *ic) {
  ObBtn *b = &drv_btns[drv_nb < 5 ? drv_nb : 5]; drv_nb++;
  if (on && drv_cross) { ob_btn_kick(b); drv_cross = 0; }
  float fy;
  int fired = ob_press3d(b, x, y, w, 44, primary ? 1 : on ? 2 : 0, 255, on && !primary, &fy);
  unsigned fg = primary ? RGBA(20, 12, 16, 255) : TEXT;
  // (the icon just before the label, the pair centred together)
  float tw = text_w(17, label), lx = x + w / 2 + (ic ? 15 : 0);
  if (ic) icon(ic, lx - tw / 2 - 18, fy + 22, primary ? fg : on ? ACC : DIM);
  text_center(lx, fy + 29, fg, 17, label);
  return fired;
}

static void draw_drive(void) {
  // (styled as the vault picker: its sliding stripes, Settings's title, glass cards, 3D buttons)
  pk_stripes(pk_t(), 255);
  page_title(30, 66, "Google Drive", 9, 0, 255);
  // (what the page is about goes over into what comes next: the key, the code, a sync)
  static unsigned seen, came; static int part_was; static vita2d_texture *was;
  const int part = !drive_has_key() ? 0 : drive.state == DRV_CODE ? 1 : drive.state == DRV_SYNCING ? 2 : !drive_signed_in() ? 3 : 4;
  if (fresh(&seen)) { came = now_at(); part_was = part; was = NULL; }
  else if (part != part_was) { was = grab_rows(96, H - 76); part_was = part; came = now_at(); }
  old_part(&was, run(came, 20), -50, 0, 96, W, H - 172);
  #define DR_IN(d) cv_out3(run(came + (d), 18))
  #define DR_PART(d) GROUP((1 - DR_IN(d)) * 36, 0, 1, 0, 0, DR_IN(d))
  drv_nb = 0; drv_cross = (in.pressed & SCE_CTRL_CROSS) && !ime_open; in.pressed &= ~SCE_CTRL_CROSS;
  static char message[sizeof drive.message], file[sizeof drive.file];
  const int now = flag_get(drive.state), busy = now == DRV_SYNCING || now == DRV_CODE;
  const int told = drive_said(message, file); // (after its state: what was said before that is in it)
  // a sync that just ended: the vault is read again (or, fetched from the picker, opened)
  if (told && drive_was == DRV_SYNCING && !drive.signing && (now == DRV_DONE || now == DRV_FAILED)) {
    if (drive_fetching) {
      drive_fetching = 0;
      sfx(now == DRV_DONE ? SFX_DONE : SFX_ERROR);
      if (lv_is_vault(drive_fetch_root)) { find_vaults_soon(0); say(message); open_vault(drive_fetch_root); drive_was = now; return; }
    } else if (loaded_vault) {
      sfx(now == DRV_DONE ? SFX_DONE : SFX_ERROR);
      if (drive.down || drive.conflicts || drive.here) { say(message); drive_was = now; reopen_after_sync(); return; }
    }
  }
  if (drive_was == DRV_CODE && now == DRV_DONE) sfx(SFX_DONE);
  if (told) drive_was = now;
  if (drive_ask_secret && !ime_open) { drive_ask_secret = 0; ime_start(8, "Client secret", "", 0); }

  int y = 134; // (under the title)
  if (!drive_has_key()) {
    // ---- no key yet ----
    const char *lines[] = {
      "Lewd Vault keeps a vault in step with the \"Lewd Vault\" folder your PC syncs to Google Drive.",
      "The Vita signs in with a code, so it needs its own key from your PC's Google Cloud project:",
      "1. console.cloud.google.com, the same project as the PC's key: Credentials, Create credentials,",
      "   OAuth client ID, type \"TVs and Limited Input devices\".",
      "2. Type its Client ID and Client secret here (or put them, one a line, in",
      "   ux0:data/LWDV00001/google.txt). It only ever reaches the files Lewd Vault made.",
    };
    DR_PART(0);
    ob_glass(20, y - 26, W - 40, 6 * 28 + 20, 20, 255);
    for (int k = 0; k < 6; k++) text(36, y + k * 28, k < 2 ? TEXT : DIM, 16, lines[k]);
    y += 6 * 28 + 24;
    if (drive_button(30, y, 260, "Type the key", 1, 1, "key") || ((in.pressed & SCE_CTRL_CROSS) && !ime_open)) ime_start(7, "Client ID (….apps.googleusercontent.com)", "", 0);
  } else if (drive.state == DRV_CODE) {
    // ---- signing in: the QR code and the code ----
    char url[160];
    snprintf(url, sizeof url, "%s", drive.url[0] ? drive.url : "https://www.google.com/device");
    { GROUP(0, 0, 0.86f + 0.14f * cv_back(run(came, 24)), 180, 260, DR_IN(0)); ob_glass(20, 100, 320, 320, 24, 255); draw_qr(url, 30, 110, 300); }
    int x = 370;
    DR_PART(4);
    ob_glass(x - 16, 100, W - x - 4, 320, 24, 255);
    text(x, 132, DIM, 17, "On your phone, scan the code (or open");
    text(x, 158, ACC, 18, url);
    text(x, 188, DIM, 17, "then type this code and allow Lewd Vault:");
    code_text(came + 12, x, 252, TEXT, 54, drive.user_code);
    int64_t left = (int64_t)(drive.code_until - sceKernelGetProcessTimeWide()) / 1000000;
    if (left < 0) left = 0;
    char b[80];
    snprintf(b, sizeof b, "%lld:%02lld", (long long)(left / 60), (long long)(left % 60));
    text(x, 292, FAINT, 15, "Waiting for the phone…  the code lasts");
    roll_text(key_of(50, 1, 1), x + text_w(15, "Waiting for the phone…  the code lasts "), 292, left < 60 ? ACC2 : FAINT, 15, b, 0);
    text(x, 314, FAINT, 15, "It only reaches the files Lewd Vault made in your Drive.");
    if (drive_button(x, 346, 200, "Stop", 0, 0, "stopc") || (in.pressed & SCE_CTRL_CIRCLE)) { drive_cancel(); in.pressed &= ~SCE_CTRL_CIRCLE; }
    in.pressed &= ~SCE_CTRL_CIRCLE;
  } else if (drive.state == DRV_SYNCING) {
    // ---- busy: asking for a code, or a sync ----
    DR_PART(0);
    ob_glass(20, y - 22, W - 40, drive.signing ? 60 : 220, 20, 255);
    spinner(44, y + 4, 12);
    text(66, y + 10, TEXT, 20, message);
    if (!drive.signing) {
      const int64_t big = drive.all;
      const float part = big > 0 ? cv_01((drive.at + drive.frac * drive.n) / (float)big) : 0; // (of the big file on its way)
      float f = drive.total ? fminf(1, (drive.done + part) / (float)drive.total) : 0;
      pill_progress(30, y + 34, W - 60, 20, f, 255);
      char b[200];
      snprintf(b, sizeof b, "%d of %d  ·  %d up  ·  %d down%s", drive.done, drive.total, drive.up, drive.down,
               drive.failed ? "  ·  some failed" : "");
      roll_text(key_of(50, 2, 1), 30, y + 80, DIM, 16, b, 0);
      if (drive.bytes_left > 0) { snprintf(b, sizeof b, "%lld MB still to come", (long long)(drive.bytes_left >> 20)); roll_text(key_of(50, 3, 1), 30, y + 104, FAINT, 15, b, 0); }
      const int fw = big > 0 ? W - 130 : W - 60;
      text_fit(30, y + 128, FAINT, 14, file, fw);
      if (big > 0) { snprintf(b, sizeof b, "%d%%", (int)(part * 100)); roll_text(key_of(50, 4, 1), 30 + fminf(text_w(14, file), fw) + 14, y + 128, DIM, 14, b, 0); }
      text(30, y + 170, FAINT, 15, "Keep the Vita awake and on Wi-Fi. ○ stops (what's done stays done).");
    }
    if (in.pressed & SCE_CTRL_CIRCLE) { drive_cancel(); say("Stopping…"); }
    in.pressed &= ~SCE_CTRL_CIRCLE;
  } else if (!drive_signed_in()) {
    // ---- signed out ----
    DR_PART(0);
    ob_glass(20, y - 26, W - 40, 68, 20, 255);
    text(36, y, TEXT, 17, "Sign in once: the Vita shows a QR code and a short code for your phone.");
    if (message[0]) text_fit(36, y + 28, drive.state == DRV_FAILED ? ACC2 : FAINT, 15, message, W - 72);
    y += 70;
    int n = 2;
    if (drive_button(30, y, 300, "Sign in with your phone", drive_sel == 0, 1, "phone")) { sfx(SFX_OPEN); drive_sign_in(); }
    if (drive_button(30, y + 62, 300, "Change the key", drive_sel == 1, 0, "key")) ime_start(7, "Client ID", drive_key_id(), 0);
    if (in.pressed & SCE_CTRL_DOWN) drive_sel = (drive_sel + 1) % n;
    if (in.pressed & SCE_CTRL_UP) drive_sel = (drive_sel + n - 1) % n;
  } else {
    // ---- signed in ----
    char b[300];
    DR_PART(0);
    if (drive_last_sync()[0]) snprintf(b, sizeof b, "Signed in  ·  last sync %s", drive_last_sync()); else snprintf(b, sizeof b, "Signed in");
    ob_glass(20, y - 26, W - 40, 66, 20, 255);
    text(36, y, TEXT, 17, b);
    if (message[0]) text_fit(36, y + 26, drive.state == DRV_FAILED ? ACC2 : FAINT, 15, message, W - 72);
    y += 66;
    const char *opts[4];
    int n = 0;
    char l1[120], l2[120];
    int fetch = drive_return == S_PICK || !loaded_vault; // (from the picker: a vault from Drive, not this one)
    if (!fetch) { snprintf(l1, sizeof l1, "Sync now with “%s”", drive_folder_of_vault()); opts[n++] = l1; }
    else {
      opts[n++] = "Get “Lewd Vault” from Drive";
      snprintf(l2, sizeof l2, "Get “Lewd Vault (encrypted)”");
      opts[n++] = l2;
    }
    int sign_out = n;
    opts[n++] = "Sign out";
    const char *ics[4] = { fetch ? "cloud" : "refresh", fetch ? "lock" : "signout", "signout", "signout" };
    ics[sign_out] = "signout";
    if (drive_sel >= n) drive_sel = 0;
    int go = -1;
    for (int k = 0; k < n; k++) if (drive_button(30, y + k * 62, 440, opts[k], drive_sel == k, k == 0, ics[k])) { go = k; drive_sel = k; }
    if (in.pressed & SCE_CTRL_DOWN) drive_sel = (drive_sel + 1) % n;
    if (in.pressed & SCE_CTRL_UP) drive_sel = (drive_sel + n - 1) % n;
    DR_PART(6);
    ob_glass(490, y - 6, W - 510, 112, 20, 255);
    text(506, y + 20, DIM, 14, "Both ways, as on the PC: what changed on one side goes to");
    text(506, y + 40, DIM, 14, "the other. When both changed a file, the Vita's copy wins");
    text(506, y + 60, DIM, 14, "and Drive's is kept beside it (the lists are merged).");
    text(506, y + 80, DIM, 14, "Nothing is deleted on a first sync.");
    if (go == sign_out) { sfx(SFX_CLOSE); drive_sign_out(); drive_sel = 0; }
    else if (go >= 0 && !fetch) {
      // everything written first, then nothing more until it's done
      undo_commit();
      save_edits_now();
      views_save_async();
      resume_save();
      sfx(SFX_START); // (all of it on the card before the sync looks: drive_before)
      drive_sync(vault.root, drive_folder_of_vault(), 1);
    } else if (go >= 0) {
      const char *folder = go == 0 ? "Lewd Vault" : "Lewd Vault (encrypted)";
      snprintf(drive_fetch_root, sizeof drive_fetch_root, "ux0:data/LewdVault/%s (Drive)", go == 0 ? "Lewd Vault" : "Encrypted vault");
      drive_fetching = 1;
      sfx(SFX_START);
      drive_sync(drive_fetch_root, folder, 0);
    }
  }
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (!busy && drive_return == S_PICK) { // (○ back, as the picker shows its buttons)
    int bw = text_w(15, "Back");
    text(W - 40 - bw, H - 30, DIM, 15, "Back");
    pad_badge(W - 40 - bw - 18, H - 35, 11, PB_CIRCLE, 255);
  }
  if (!busy && (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); screen = drive_return; if (screen == S_PICK) find_vaults_soon(0); }
  if (loaded_vault && drive_return != S_PICK) draw_bar();
  #undef DR_IN
  #undef DR_PART
}
