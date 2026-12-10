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
// (a 3D surface you press: onboarding.c draws it; style 0 grey, 1 the accent, 2 grey lit by the accent
//  (the chosen one); returns 1 once its press has played out; *face_y: where its face is, for what's on it)
typedef struct { float d, dv; unsigned rel_at, fire; int was_held; } ObBtn;
static int ob_press3d(ObBtn *b, float x, float y, float w, float h, int style, int a, int focus, float *face_y);
static void ob_btn_kick(ObBtn *b);

// Each vault's look in the picker: a folder design and a colour, chosen with △. Kept in the app's own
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
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS | SCE_CTRL_TRIANGLE)) || (in.tap && !hit(px, py, pw, ph))) look_close();
  in.pressed = 0;
  in.tap = 0;
}

// (the picker's background: wide diagonal stripes of the accent, dim on the background, sliding slowly
//  sideways. One seamless tile, made once (a stripe every PK_P pixels across, leaning as / does), drawn
//  as many times as covers the screen)
#define PK_P 240
#define PK_TH 320 // (PK_TH * 0.75 = PK_P: the tile meets itself top to bottom)
static vita2d_texture *pk_tile;
static void pk_stripes(float t, int a) {
  if (!pk_tile && (pk_tile = tex_new(PK_P, PK_TH))) {
    uint8_t *d = vita2d_texture_get_datap(pk_tile);
    unsigned stride = vita2d_texture_get_stride(pk_tile);
    for (int y = 0; y < PK_TH; y++)
      for (int x = 0; x < PK_P; x++) {
        float v = fmodf(x + 0.5f + (y + 0.5f) * 0.75f, PK_P); // (across the stripes)
        float al = v < 112 ? fminf(1, fminf(v, 112 - v) + 0.5f) : 0; // (a stripe 112 wide, its edges smooth)
        uint8_t *q = d + y * stride + x * 4;
        q[0] = q[1] = q[2] = 255; q[3] = (uint8_t)(255 * fmaxf(0, al));
      }
    vita2d_texture_set_filters(pk_tile, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
  vita2d_draw_rectangle(0, 0, W, H, BG);
  if (pk_tile) {
    float ox = fmodf(t * 20.7f, PK_P); // (sliding right, slowly)
    unsigned c = with_alpha(ACC, 34 * a / 255);
    for (float y = 0; y < H; y += PK_TH)
      for (float x = ox - PK_P; x < W; x += PK_P) vita2d_draw_texture_tint(pk_tile, x, y, c);
  }
  grad(0, 0, W, 150, BG, 230 * a / 255, 0, 0);       // (dimmer under the title)
  grad(0, H - 120, W, 120, BG, 0, 200 * a / 255, 0); // (and at the foot)
}
// (only the stripes, in `col`, over whatever is there: the loading screen's, very faint)
static void pk_stripes_over(float t, unsigned col) {
  if (!pk_tile) { pk_stripes(t, 0); }
  if (!pk_tile) return;
  float ox = fmodf(t * 20.7f, PK_P);
  for (float y = 0; y < H; y += PK_TH)
    for (float x = ox - PK_P; x < W; x += PK_P) vita2d_draw_texture_tint(pk_tile, x, y, col);
}
// (a button's key on the Vita, as on the pad: a dark disc with its own mark in its own colour,
//  △ green, □ pink, ○ red, ✕ blue; r its radius)
static void pad_badge(float bx, float by, float r, int kind, int a) {
  circle(bx, by + 1.5f, r + 1, RGBA(0, 0, 0, a / 2));
  circle(bx, by, r, RGBA(24, 24, 28, a));
  circle(bx, by, r, with_alpha(TEXT, a / 10));
  static const unsigned C[4] = {RGBA(64, 214, 160, 255), RGBA(236, 132, 200, 255), RGBA(240, 90, 90, 255), RGBA(110, 160, 255, 255)};
  unsigned g = with_alpha(C[kind & 3], a);
  float th = r / 10;
  float px[4], py[4]; int n;
  if (kind == 0) { float tr = r * 0.54f; n = 3; px[0] = bx; py[0] = by - tr; px[1] = bx + tr * 0.866f; py[1] = by + tr * 0.5f; px[2] = bx - tr * 0.866f; py[2] = by + tr * 0.5f; }
  else if (kind == 1) { float h = r * 0.4f; n = 4; px[0] = bx - h; py[0] = by - h; px[1] = bx + h; py[1] = by - h; px[2] = bx + h; py[2] = by + h; px[3] = bx - h; py[3] = by + h; }
  else if (kind == 2) { for (int k = 0; k < 40; k++) { float an = k * 6.2832f / 40; circle(bx + cosf(an) * r * 0.46f, by + sinf(an) * r * 0.46f, th, g); } return; }
  else { float h = r * 0.42f; for (int k = 0; k <= 10; k++) { float t = k / 10.0f; circle(bx - h + 2 * h * t, by - h + 2 * h * t, th, g); circle(bx - h + 2 * h * t, by + h - 2 * h * t, th, g); } return; }
  for (int e = 0; e < n; e++) {
    float ax = px[e], ay = py[e], cx = px[(e + 1) % n], cy = py[(e + 1) % n];
    for (int k = 0; k <= 10; k++) { float t = k / 10.0f; circle(ax + (cx - ax) * t, ay + (cy - ay) * t, th, g); }
  }
}
enum { PB_TRI, PB_SQUARE, PB_CIRCLE, PB_CROSS };
static vita2d_font *script_font; // (the title's: Great Vibes, script.ttf, SIL OFL)
// (a page's title as Settings draws it: the word in bold at 52 with a soft drop in the accent's shade, a
//  heart for the dot of the i at byte `dot` (-1: none), a stroke under it. On a plain background the
//  i's own dot is covered with the background first; on a patterned one the heart covers it alone)
static void page_title_dot(float x, int ty, const char *word, int dot, int plain, int a, unsigned shade);
static void page_title2(float x, int ty, const char *word, int dot, int dot2, int plain, int a) {
  const int ts = 52;
  unsigned shade = with_alpha(mix_col(with_alpha(BG, 255), ACC, 0.45f), a);
  text((int)x + 3, ty + 3, shade, ts, word);
  text((int)x + 1, ty, with_alpha(TEXT, a), ts, word);
  text((int)x, ty, with_alpha(TEXT, a), ts, word);
  page_title_dot(x, ty, word, dot, plain, a, shade);
  page_title_dot(x, ty, word, dot2, plain, a, shade);
  rrect(x, ty + 13, text_w(ts, word) * 0.55f, 5, 2, with_alpha(ACC, 200 * a / 255));
}
static void page_title(float x, int ty, const char *word, int dot, int plain, int a) { page_title2(x, ty, word, dot, -1, plain, a); }
// (the heart over one i)
static void page_title_dot(float x, int ty, const char *word, int dot, int plain, int a, unsigned shade) {
  const int ts = 52;
  if (dot >= 0) {
    char pre[64]; int n = dot < 62 ? dot : 62;
    memcpy(pre, word, n); pre[n] = 0; float w0 = text_w(ts, pre);
    pre[n] = word[n]; pre[n + 1] = 0; float w1 = text_w(ts, pre);
    float ix = x + (w0 + w1) / 2.0f;
    float beat = 1 + 0.08f * fmaxf(0, sinf(frame_no * 0.12f)) * (frame_no % 150 < 26); // (a beat now and then)
    if (plain) rrect(ix - 9, ty - 48, 19, 19, 2, BG);
    else heart(ix + 4, ty - 32, 15, shade); // (its drop, as the letters': the heart itself covers the dot)
    heart(ix + 1, ty - 35, 15 * beat, with_alpha(ACC, a));
  }
}
// (a title in the script, its words drawn apart (the script's own space is too narrow), a soft drop
//  in the accent's shade under it; y its baseline. Its width back)
static float pk_script(float x, float y, int size, const char *s, int a) {
  if (!script_font) script_font = vita2d_load_font_file("app0:script.ttf");
  if (!script_font) { text((int)x, (int)y - size / 3, with_alpha(TEXT, a), size / 2, s); return text_w(size / 2, s); }
  unsigned sh = with_alpha(mix_col(BG, ACC, 0.5f), a), fg = with_alpha(TEXT, a);
  char w[64]; float cx = x; const char *p = s;
  while (*p) {
    int n = 0; while (p[n] && p[n] != ' ' && n < 63) n++;
    memcpy(w, p, n); w[n] = 0;
    vita2d_font_draw_text(script_font, (int)cx + 2, (int)y + 3, sh, size, w);
    vita2d_font_draw_text(script_font, (int)cx, (int)y, fg, size, w);
    cx += vita2d_font_text_width(script_font, size, w);
    p += n; while (*p == ' ') { p++; cx += size * 0.35f; }
  }
  return cx - x;
}
static void draw_pick(void) {
  // (the same liquid look as the first start, so one flows into the other; each piece comes in after the last)
  static unsigned born, last_seen;
  if (!born || frame_no - last_seen > 2) born = frame_no;
  last_seen = frame_no;
  float age = frame_no - born, t = frame_no * 0.016f;
  #define PK_IN(d) ob_out((age - (d)) / 16.0f)
  pk_stripes(t, 255);
  { // the title: the heart beating beside the name, in a script
    float e = PK_IN(0), beat = powf(fmaxf(0, sinf(t * 2.4f)), 6);
    heart(62, 76 + (1 - e) * 10, 16 * (1 + 0.12f * beat) * (0.4f + 0.6f * ob_back(e)), with_alpha(ACC, (int)(255 * e)));
    pk_script(92 - (1 - e) * 20, 97, 62, "Lewd Vault", (int)(255 * e));
  }
  unsigned ink = RGBA(20, 12, 16, 255);
  // (the buttons are the welcome page's 3D ones (ob_press3d): pressed in, they sink; let go, they spring
  //  back, flash and ring with light, and what they do happens once that has played out)
  static ObBtn b_new, b_pc, b_drive, b_rows[32];
  if (nfound == 0) {
    // the first start: a new vault here (nothing else needed), or the PC's copied over, or Drive's
    float e0 = PK_IN(6);
    text(40 + (1 - e0) * 30, 160, with_alpha(TEXT, (int)(255 * e0)), 22, "No vault on this Vita yet");
    text(40 + (1 - e0) * 30, 188, with_alpha(DIM, (int)(255 * e0)), 16, "A vault is where your saved pictures, videos and comics go.");
    int bx = 40, by = 206, bw = W - 80;
    int go_new = 0, go_pc = 0, go_drive = 0;
    if (in.pressed & SCE_CTRL_CROSS) ob_btn_kick(&b_new);
    if (in.pressed & SCE_CTRL_TRIANGLE) ob_btn_kick(&b_pc);
    if (in.pressed & SCE_CTRL_SQUARE) ob_btn_kick(&b_drive);
    { // the main button: the accent, raised, a glint now and then
      float e = PK_IN(10), y = by + (1 - ob_back(e)) * 30, fy;
      int a = (int)(255 * fminf(1, e * 1.4f));
      float glow = 0.5f + 0.5f * sinf(t * 3.2f), h = 74;
      rrect_round(bx - 6, y - 6, bw + 12, h + 18, 24, with_alpha(ACC, (int)((14 + 22 * glow) * a / 255)));
      go_new = ob_press3d(&b_new, bx, y, bw, h, 1, a, 0, &fy);
      float gl = fmodf(t * 0.4f, 1.8f);
      if (gl < 1) rrect_round(bx + 20 + gl * (bw - 60), fy + 4, 22, h - 8, 11, RGBA(255, 255, 255, (int)(36 * sinf(gl * 3.14159f) * a / 255)));
      circle(bx + 40, fy + h / 2, 22, RGBA(255, 255, 255, 60 * a / 255));
      icon_sc("plus", bx + 40, fy + h / 2, 1.1f + 0.08f * glow, with_alpha(ink, a));
      text(bx + 76, fy + 33, with_alpha(ink, a), 20, "Start a new vault on this Vita");
      text(bx + 76, fy + 57, RGBA(20, 12, 16, 200 * a / 255), 14, "Empty, in ux0:data/LewdVault/My Vault  ·  fill it from the Browser and Comics");
      text(bx + bw - 44, fy + 45, with_alpha(ink, a), 18, "✕");
    }
    int y2 = by + 96;
    { // the PC's vault: a raised grey card, its lines each with an icon
      float e = PK_IN(16), x = bx + (1 - ob_back(e)) * 40, fy;
      int a = (int)(255 * fminf(1, e * 1.4f));
      go_pc = ob_press3d(&b_pc, x, y2, bw, 120, 0, a, 0, &fy);
      ob_bubble("refresh", x + 36, fy + 38, e, 0, a);
      text(x + 66, fy + 32, with_alpha(TEXT, a), 17, "Or use the vault from the PC app (optional)");
      text(x + 66, fy + 56, with_alpha(DIM, a), 14, "Copy its folder (\"Image Vault data\", or data.temp for Untraceable) into  ux0:data/LewdVault/");
      text(x + 66, fy + 78, with_alpha(DIM, a), 14, "with VitaShell (SELECT starts its FTP) or Content Manager, then press △ to look again.");
      icon("sec_lock", x + 72, fy + 100, with_alpha(FAINT, a));
      text(x + 86, fy + 105, with_alpha(FAINT, a), 13, "An Untraceable vault stays encrypted on the card and opens with its password.");
    }
    { // Google Drive: a raised capsule at the foot
      float e = PK_IN(22), fy;
      int a = (int)(255 * fminf(1, e * 1.4f)), dw = 320;
      float dy = H - 76 + (1 - e) * 20;
      go_drive = ob_press3d(&b_drive, 40, dy, dw, 52, 0, a, 0, &fy);
      ob_bubble("save", 72, fy + 26, e, 1, a);
      text(102, fy + 32, with_alpha(TEXT, a), 17, "From Google Drive");
      pad_badge(40 + dw - 30, fy + 26, 13, PB_SQUARE, a);
    }
    if (go_drive) { sfx(SFX_OPEN); open_drive(S_PICK); return; }
    if (go_pc) { born = frame_no - 10; find_vaults(); if (!nfound) say("Still no vault in ux0:data/LewdVault/"); return; }
    if (go_new) {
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
  // (with the look chooser open, the rows take nothing)
  int keep_tap = in.tap, keep_touch = in.touching;
  if (look_open >= 0) { in.tap = 0; in.touching = 0; }
  if (look_open < 0 && (in.pressed & SCE_CTRL_CROSS) && pick_sel < 32) ob_btn_kick(&b_rows[pick_sel]);
  for (int k = 0; k < nfound && k < 32; k++) {
    int y = 162 + k * 70;
    int on = k == pick_sel;
    float e = PK_IN(10 + k * 4), x = 40 + (1 - ob_back(e)) * 50, fy;
    int a = (int)(255 * fminf(1, e * 1.4f));
    // (its folder: tapped, the look chooser; before the row's own press takes the tap)
    if (look_open < 0 && hit(40, y, 60, 56)) { pick_sel = k; look_open = k; look_row = 0; look_born = frame_no; sfx(SFX_OPEN); in.tap = 0; }
    int go = ob_press3d(&b_rows[k], x, y, W - 80, 56, on ? 2 : 0, a, on && age > 16, &fy);
    int untr = lv_is_untraceable(found[k]);
    vault_folder(found[k], x + 34, fy + 28, ob_back(e), 0, untr, a);
    const char *nm = strrchr(found[k], '/');
    text_fit(x + 66, fy + 25, with_alpha(TEXT, a), 20, nm ? nm + 1 : found[k], W - 280);
    text_fit(x + 66, fy + 46, with_alpha(FAINT, a), 15, found[k], W - 280);
    if (untr) { // (a small accent capsule)
      int uw = text_w(14, "Untraceable") + 22;
      rrect_round(W - 100 - uw, fy + 14, uw, 28, 14, with_alpha(mix_col(SURF2, ACC, 0.4f), a));
      text(W - 100 - uw + 11, fy + 33, with_alpha(TEXT, a), 14, "Untraceable");
    }
    icon_sc("chev_r", W - 70 + (on ? sinf(t * 5) * 2 : 0), fy + 28, 1, with_alpha(on ? ACC : DIM, a));
    if (b_rows[k].was_held) pick_sel = k;
    if (go && look_open < 0) { pick_sel = k; sfx(SFX_SELECT); open_vault(found[k]); return; }
  }
  if (look_open >= 0) { in.tap = keep_tap; in.touching = keep_touch; }
  if (look_open >= nfound) look_open = -1;
  if (look_open >= 0) { draw_look(); return; }
  if (in.pressed & SCE_CTRL_TRIANGLE) { look_open = pick_sel; look_row = 0; look_born = frame_no; sfx(SFX_OPEN); return; }
  { // (the hint for △, small, at the right of the heading)
    float e = PK_IN(8);
    const char *hs = "the look of a vault  \u00b7  tap its folder";
    int a = (int)(255 * e), hw = text_w(14, hs);
    text(W - 40 - hw, 150, with_alpha(DIM, a), 14, hs);
    pad_badge(W - 40 - hw - 16, 145, 11, PB_TRI, a);
  }
  if (in.pressed & SCE_CTRL_DOWN) { pick_sel = (pick_sel + 1) % nfound; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { pick_sel = (pick_sel + nfound - 1) % nfound; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_SQUARE) ob_btn_kick(&b_drive);
  { // Google Drive: a raised capsule at the foot
    float e = PK_IN(14 + nfound * 4), fy;
    int a = (int)(255 * fminf(1, e * 1.4f)), dw = 300;
    float dy = H - 70 + (1 - e) * 20;
    int go = ob_press3d(&b_drive, 40, dy, dw, 48, 0, a, 0, &fy);
    ob_bubble("save", 70, fy + 24, e, 2, a);
    text(98, fy + 30, with_alpha(TEXT, a), 16, "From Google Drive");
    pad_badge(40 + dw - 28, fy + 24, 12, PB_SQUARE, a);
    if (go) { sfx(SFX_OPEN); open_drive(S_PICK); }
  }
  #undef PK_IN
}
