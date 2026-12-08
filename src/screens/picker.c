// The vault picker and the look chooser.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the picker: which vault, or how to put one on the Vita -----
static void open_drive(int from); // (drive_ui.c)
static void icon(const char *name, float cx, float cy, unsigned col);
static float ob_out(float u);
static float ob_back(float u);
static void ob_glass(float x, float y, float w, float h, float r, int a);
static void ob_bubble(const char *ic, float cx, float cy, float e, int k, int a);
static void ob_backdrop(float par, int A);
static void icon_sc(const char *name, float cx, float cy, float sc, unsigned col);
static void icon_pop(const char *name, float cx, float cy, float sc, unsigned col);

// Each vault's look in the picker: a folder design and a colour, chosen with □. Kept in the app's own
// data (a line each: design, colour, the vault's path), never in the vault.
#define LOOKS_FILE DATA "/vault_looks.txt"
static const char *const FD_NAME[] = {"fd_classic", "fd_round", "fd_open", "fd_heart", "fd_star", "fd_stack"};
static const char *const FD_LABEL[] = {"Classic", "Rounded", "Open", "Heart", "Star", "Stacked"};
enum { NFD = 6, NLC = 8 };
static const char *const LC_LABEL[NLC] = {"Accent", "Rose", "Coral", "Amber", "Mint", "Sky", "Violet", "Silver"};
static unsigned look_col(int c) {
  static const unsigned C[NLC] = {0, RGBA(255, 120, 170, 255), RGBA(255, 128, 100, 255), RGBA(255, 196, 84, 255),
                                  RGBA(96, 220, 170, 255), RGBA(96, 180, 255, 255), RGBA(170, 130, 255, 255), RGBA(206, 210, 222, 255)};
  return c <= 0 || c >= NLC ? ACC : C[c];
}
static struct { char path[512]; unsigned char d, c; } looks[32];
static int nlooks, looks_read;
static void looks_load(void) {
  if (looks_read) return;
  looks_read = 1;
  FILE *fp = fopen(LOOKS_FILE, "r");
  if (!fp) return;
  char ln[600];
  while (nlooks < 32 && fgets(ln, sizeof ln, fp)) {
    int d, c, n = 0;
    if (sscanf(ln, "%d\t%d\t%n", &d, &c, &n) != 2 || !n) continue;
    char *p = ln + n;
    p[strcspn(p, "\r\n")] = 0;
    if (!*p) continue;
    snprintf(looks[nlooks].path, sizeof looks[0].path, "%s", p);
    looks[nlooks].d = d >= 0 && d < NFD ? d : 0;
    looks[nlooks].c = c >= 0 && c < NLC ? c : 0;
    nlooks++;
  }
  fclose(fp);
}
static void looks_save(void) {
  FILE *fp = fopen(LOOKS_FILE ".tmp", "w");
  if (!fp) return;
  for (int k = 0; k < nlooks; k++) fprintf(fp, "%d\t%d\t%s\n", looks[k].d, looks[k].c, looks[k].path);
  int ok = fclose(fp) == 0;
  if (ok) { sceIoRemove(LOOKS_FILE); sceIoRename(LOOKS_FILE ".tmp", LOOKS_FILE); }
}
// (the vault's entry, made when asked to: a vault never given a look has the classic one in the accent)
static int look_of(const char *path, int make) {
  looks_load();
  for (int k = 0; k < nlooks; k++) if (!strcmp(looks[k].path, path)) return k;
  if (!make) return -1;
  if (nlooks == 32) { memmove(looks, looks + 1, sizeof looks[0] * 31); nlooks--; }
  memset(&looks[nlooks], 0, sizeof looks[0]);
  snprintf(looks[nlooks].path, sizeof looks[0].path, "%s", path);
  return nlooks++;
}
// A vault's folder at (cx, cy): its design in its colour, a little lock on an encrypted one
static void vault_folder(const char *path, float cx, float cy, float sc, int big, int untr, int a) {
  int k = look_of(path, 0), d = k >= 0 ? looks[k].d : 0;
  unsigned col = look_col(k >= 0 ? looks[k].c : 0);
  char nm[24];
  snprintf(nm, sizeof nm, big ? "%s_l" : "%s", FD_NAME[d]);
  float r = (big ? 50 : 26) * sc;
  circle(cx, cy + 2, r, RGBA(0, 0, 0, 36 * a / 255));
  circle(cx, cy, r, with_alpha(mix_col(SURF2, col, 0.22f), 200 * a / 255));
  icon_pop(nm, cx, cy, sc, with_alpha(col, a));
  if (untr) {
    float bx = cx + r * 0.62f, by = cy + r * 0.62f, br = (big ? 15 : 10) * sc;
    circle(bx, by, br + 2, with_alpha(BG, a));
    circle(bx, by, br, with_alpha(col, a));
    icon_sc("sec_lock", bx, by, (big ? 0.85f : 0.6f) * sc, RGBA(20, 12, 16, a));
  }
}

// ----- the look chooser: a glass sheet over the picker -----
static int look_open = -1, look_row; // (which vault in found[], or -1; the row: designs, colours)
static unsigned look_born;
static void look_close(void) { look_open = -1; looks_save(); sfx(SFX_CLOSE); }
static void draw_look(void) {
  int k = look_of(found[look_open], 1), untr = lv_is_untraceable(found[look_open]);
  float u = fminf(1, (frame_no - look_born) / 14.0f), e = ob_back(u);
  int a = (int)(255 * fminf(1, u * 1.6f));
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 150 * a / 255));
  const int pw = 600, ph = 370, px = (W - pw) / 2;
  float py = (H - ph) / 2 + (1 - e) * 40;
  ob_glass(px, py, pw, ph, 26, a);
  const char *nm = strrchr(found[look_open], '/');
  icon("palette", px + 34, py + 34, with_alpha(ACC, a));
  text_fit(px + 56, py + 41, with_alpha(TEXT, a), 20, nm ? nm + 1 : found[look_open], pw - 90);
  vault_folder(found[look_open], px + pw / 2, py + 120, e, 1, untr, a);
  // (the designs: a tile each, the colour it'll have)
  unsigned col = look_col(looks[k].c);
  const int tw = 76, tg = 10, tx0 = px + (pw - NFD * tw - (NFD - 1) * tg) / 2;
  float ty = py + 196;
  for (int j = 0; j < NFD; j++) {
    int x = tx0 + j * (tw + tg), on = j == looks[k].d;
    rrect_round(x, ty, tw, 62, 16, with_alpha(on ? mix_col(SURF2, col, 0.3f) : SURF2, (on ? 230 : 150) * a / 255));
    icon(FD_NAME[j], x + tw / 2, ty + 31, with_alpha(on ? col : DIM, a));
    if (on && look_row == 0) focus_ring(x, ty, tw, 62);
    if (hit(x, ty, tw, 62)) { look_row = 0; if (!on) { looks[k].d = j; sfx(SFX_TICK); } }
  }
  // (the colours: a dot each)
  float cy = py + 296;
  const int cg = 52, cx0 = px + pw / 2 - (NLC - 1) * cg / 2;
  for (int j = 0; j < NLC; j++) {
    int x = cx0 + j * cg, on = j == looks[k].c;
    if (on) circle(x, cy, 21, with_alpha(look_row == 1 ? ACC : TEXT, a));
    if (on) circle(x, cy, 18, with_alpha(BG, a));
    circle(x, cy, 15, with_alpha(look_col(j), a));
    circle(x, cy - 5, 8, RGBA(255, 255, 255, 40 * a / 255));
    if (hit(x - 22, cy - 22, 44, 44)) { look_row = 1; if (!on) { looks[k].c = j; sfx(SFX_TICK); } }
  }
  char b[64];
  snprintf(b, sizeof b, "%s  ·  %s", FD_LABEL[looks[k].d], LC_LABEL[looks[k].c]);
  text_center(px + pw / 2, cy + 44, with_alpha(DIM, a), 14, b);
  text(px + pw - 24 - text_w(13, "○ done"), py + 40, with_alpha(FAINT, a), 13, "○ done");
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { int r = look_row; look_row = in.pressed & SCE_CTRL_DOWN ? 1 : 0; if (r == look_row) sfx_bump(); else sfx(SFX_TICK); }
  int dx = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
  if (dx) {
    int n = look_row ? NLC : NFD, v = (look_row ? looks[k].c : looks[k].d) + dx;
    if (v < 0 || v >= n) sfx_bump();
    else { if (look_row) looks[k].c = v; else looks[k].d = v; sfx(SFX_TICK); }
  }
  // (closed with ○ or ✕, or a tap outside it)
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS | SCE_CTRL_SQUARE)) || (in.tap && !hit(px, py, pw, ph))) look_close();
  in.pressed = 0;
  in.tap = 0;
}

static void draw_pick(void) {
  // (the same liquid look as the first start, so one flows into the other; each piece comes in after the last)
  static unsigned born, last_seen;
  if (!born || frame_no - last_seen > 2) born = frame_no;
  last_seen = frame_no;
  float age = frame_no - born, t = frame_no * 0.016f;
  #define PK_IN(d) ob_out((age - (d)) / 16.0f)
  ob_backdrop(0, 255);
  { // the title: the heart beating beside the name
    float e = PK_IN(0), beat = powf(fmaxf(0, sinf(t * 2.4f)), 6);
    heart(62, 62 + (1 - e) * 10, 14 * (1 + 0.12f * beat) * (0.4f + 0.6f * ob_back(e)), with_alpha(ACC, (int)(255 * e)));
    text(90 - (1 - e) * 20, 74, with_alpha(TEXT, (int)(255 * e)), 34, "Lewd Vault");
    text(92, 102, with_alpha(DIM, (int)(255 * PK_IN(4))), 18, "for PS Vita");
  }
  unsigned ink = RGBA(20, 12, 16, 255);
  int held_any = in.touching && !in.moved;
  if (nfound == 0) {
    // the first start: a new vault here (nothing else needed), or the PC's copied over, or Drive's
    float e0 = PK_IN(6);
    text(40 + (1 - e0) * 30, 160, with_alpha(TEXT, (int)(255 * e0)), 22, "No vault on this Vita yet");
    text(40 + (1 - e0) * 30, 188, with_alpha(DIM, (int)(255 * e0)), 16, "A vault is where your saved pictures, videos and comics go.");
    int bx = 40, by = 206, bw = W - 80;
    { // the main button: the accent, its glass sheen, a glint now and then, breathing a glow
      float e = PK_IN(10), y = by + (1 - ob_back(e)) * 30;
      int a = (int)(255 * fminf(1, e * 1.4f));
      int held = held_any && in.down_x >= bx && in.down_x < bx + bw && in.down_y >= by && in.down_y < by + 80;
      float s = held ? 0.98f : 1, w = bw * s, h = 80 * s, x = bx + (bw - w) / 2; y += (80 - h) / 2;
      float glow = 0.5f + 0.5f * sinf(t * 3.2f);
      rrect_round(x - 6, y - 6, w + 12, h + 12, 28, with_alpha(ACC, (int)((24 + 30 * glow) * a / 255)));
      rrect_round(x, y + 4, w, h, 22, RGBA(0, 0, 0, 60 * a / 255));
      rrect_round(x, y, w, h, 22, with_alpha(ACC, a));
      grad(x + 22, y, w - 44, h, ACC2, 0, 100 * a / 255, 1);
      rrect_round(x + 4, y + 2, w - 8, h * 0.4f, 16, RGBA(255, 255, 255, 36 * a / 255));
      float gl = fmodf(t * 0.4f, 1.8f);
      if (gl < 1) rrect_round(x + 20 + gl * (w - 60), y + 4, 22, h - 8, 11, RGBA(255, 255, 255, (int)(36 * sinf(gl * 3.14159f) * a / 255)));
      circle(x + 40, y + h / 2, 22, RGBA(255, 255, 255, 60 * a / 255));
      icon_sc("plus", x + 40, y + h / 2, 1.1f + 0.08f * glow, with_alpha(ink, a));
      text(x + 76, y + 36, with_alpha(ink, a), 20, "Start a new vault on this Vita");
      text(x + 76, y + 60, RGBA(20, 12, 16, 200 * a / 255), 14, "Empty, in ux0:data/LewdVault/My Vault  ·  fill it from the Browser and Comics");
      text(x + w - 44, y + 48, with_alpha(ink, a), 18, "✕");
    }
    int y2 = by + 96;
    { // the PC's vault: a glass card, its lines each with an icon
      float e = PK_IN(16), x = bx + (1 - ob_back(e)) * 40;
      int a = (int)(255 * fminf(1, e * 1.4f));
      int held = held_any && in.down_x >= bx && in.down_x < bx + bw && in.down_y >= y2 && in.down_y < y2 + 128;
      ob_glass(x + (held ? 3 : 0), y2 + (held ? 2 : 0), bw - (held ? 6 : 0), 128 - (held ? 4 : 0), 22, a);
      ob_bubble("refresh", x + 36, y2 + 40, e, 0, a);
      text(x + 66, y2 + 34, with_alpha(TEXT, a), 17, "Or use the vault from the PC app (optional)");
      text(x + 66, y2 + 58, with_alpha(DIM, a), 14, "Copy its folder (\"Image Vault data\", or data.temp for Untraceable) into  ux0:data/LewdVault/");
      text(x + 66, y2 + 80, with_alpha(DIM, a), 14, "with VitaShell (SELECT starts its FTP) or Content Manager, then press □ to look again.");
      icon("sec_lock", x + 72, y2 + 104, with_alpha(FAINT, a));
      text(x + 86, y2 + 109, with_alpha(FAINT, a), 13, "An Untraceable vault stays encrypted on the card and opens with its password.");
    }
    { // Google Drive: a glass capsule at the foot
      float e = PK_IN(22);
      int a = (int)(255 * fminf(1, e * 1.4f)), dw = 320, dy = H - 74 + (1 - e) * 20;
      int held = held_any && in.down_x >= 40 && in.down_x < 40 + dw && in.down_y >= H - 74;
      ob_glass(40 + (held ? 3 : 0), dy + (held ? 2 : 0), dw - (held ? 6 : 0), 56 - (held ? 4 : 0), 28, a);
      ob_bubble("save", 72, dy + 28, e, 1, a);
      text(102, dy + 34, with_alpha(TEXT, a), 17, "From Google Drive");
      text(40 + dw - 40, dy + 34, with_alpha(DIM, a), 16, "△");
    }
    if ((in.pressed & SCE_CTRL_TRIANGLE) || hit(40, H - 74, 320, 56)) { sfx(SFX_OPEN); open_drive(S_PICK); return; }
    if ((in.pressed & SCE_CTRL_SQUARE) || hit(bx, y2, bw, 128)) { sfx(SFX_TICK); born = frame_no - 10; find_vaults(); if (!nfound) say("Still no vault in ux0:data/LewdVault/"); return; }
    if ((in.pressed & SCE_CTRL_CROSS) || hit(bx, by, bw, 80)) {
      const char *why = NULL;
      static const char NEWV[] = "ux0:data/LewdVault/My Vault";
      if (lv_vault_create(NEWV, &why) != 0) { sfx(SFX_ERROR); say(why ? why : "It couldn't be made"); find_vaults(); return; }
      sfx(SFX_SELECT);
      say("Your vault is ready: save things into it from the Browser and Comics");
      find_vaults();
      open_vault(NEWV);
      return;
    }
    return;
  }
  { float e = PK_IN(6); text(40 + (1 - e) * 20, 150, with_alpha(DIM, (int)(255 * e)), 18, "Choose a vault"); }
  for (int k = 0; k < nfound; k++) {
    int y = 166 + k * 68;
    int on = k == pick_sel;
    float e = PK_IN(10 + k * 4), x = 40 + (1 - ob_back(e)) * 50;
    int a = (int)(255 * fminf(1, e * 1.4f));
    int held = held_any && in.down_x >= 40 && in.down_x < W - 40 && in.down_y >= y && in.down_y < y + 60;
    float pr = held ? 3 : 0;
    ob_glass(x + pr, y + pr / 2, W - 80 - 2 * pr, 60 - pr, 22, a);
    if (on) rrect_round(x + pr, y + pr / 2, W - 80 - 2 * pr, 60 - pr, 22, with_alpha(ACC, 30 * a / 255));
    int untr = lv_is_untraceable(found[k]);
    vault_folder(found[k], x + 34, y + 30, ob_back(e), 0, untr, a);
    const char *nm = strrchr(found[k], '/');
    text_fit(x + 66, y + 27, with_alpha(TEXT, a), 20, nm ? nm + 1 : found[k], W - 280);
    text_fit(x + 66, y + 48, with_alpha(FAINT, a), 15, found[k], W - 280);
    if (untr) { // (a small accent capsule)
      int uw = text_w(14, "Untraceable") + 22;
      rrect_round(W - 100 - uw, y + 16, uw, 28, 14, with_alpha(mix_col(SURF2, ACC, 0.4f), a));
      text(W - 100 - uw + 11, y + 35, with_alpha(TEXT, a), 14, "Untraceable");
    }
    icon_sc("chev_r", W - 70 + (on ? sinf(t * 5) * 2 : 0), y + 30, 1, with_alpha(on ? ACC : DIM, a));
    if (on && age > 16) focus_ring(40, y, W - 80, 60);
    if (look_open < 0 && hit(40, y, 60, 60)) { pick_sel = k; look_open = k; look_row = 0; look_born = frame_no; sfx(SFX_OPEN); in.tap = 0; }
    if (look_open < 0 && hit(40, y, W - 80, 60)) { pick_sel = k; sfx(SFX_SELECT); open_vault(found[k]); return; }
  }
  if (look_open >= nfound) look_open = -1;
  if (look_open >= 0) { draw_look(); return; }
  if (in.pressed & SCE_CTRL_SQUARE) { look_open = pick_sel; look_row = 0; look_born = frame_no; sfx(SFX_OPEN); return; }
  { // (the hint for □, small, at the right of the heading)
    float e = PK_IN(8);
    const char *hs = "□ the look of a vault  ·  tap its folder";
    text(W - 40 - text_w(14, hs), 150, with_alpha(FAINT, (int)(255 * e)), 14, hs);
  }
  if (in.pressed & SCE_CTRL_DOWN) { pick_sel = (pick_sel + 1) % nfound; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { pick_sel = (pick_sel + nfound - 1) % nfound; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_CROSS) { sfx(SFX_SELECT); open_vault(found[pick_sel]); }
  { // Google Drive: a glass capsule at the foot
    float e = PK_IN(14 + nfound * 4);
    int a = (int)(255 * fminf(1, e * 1.4f)), dw = 300, dy = H - 68 + (1 - e) * 20;
    ob_glass(40, dy, dw, 52, 26, a);
    ob_bubble("save", 70, dy + 26, e, 2, a);
    text(98, dy + 32, with_alpha(TEXT, a), 16, "From Google Drive");
    text(40 + dw - 38, dy + 32, with_alpha(DIM, a), 16, "△");
  }
  #undef PK_IN
  if ((in.pressed & SCE_CTRL_TRIANGLE) || hit(40, H - 68, 300, 52)) { sfx(SFX_OPEN); open_drive(S_PICK); }
}
