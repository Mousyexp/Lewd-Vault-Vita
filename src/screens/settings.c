// Settings, the live theme preview, the accent wheel.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- settings -----
static float set_scroll;
// The conversion services' keys (yours: ux0:data/LWDV00001/convert_keys.txt, "<service>\t<key>" a line;
// never in the app or its sources). Used for offline copies made 480p elsewhere (web.c, conv_main).
static char conv_keys[CV_N][2048];
static int conv_loaded, conv_sel;
static void conv_keys_load(void) {
  conv_loaded = 1;
  FILE *f = fopen(DATA "/convert_keys.txt", "r");
  char ln[300];
  while (f && fgets(ln, sizeof ln, f)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t');
    if (!t) continue;
    int s = atoi(ln);
    if (s >= 0 && s < CV_N) snprintf(conv_keys[s], sizeof conv_keys[s], "%s", t + 1);
  }
  if (f) fclose(f);
}
static void conv_keys_save(void) {
  FILE *f = fopen(DATA "/convert_keys.txt", "w");
  for (int s = 0; f && s < CV_N; s++) if (conv_keys[s][0]) fprintf(f, "%d\t%s\n", s, conv_keys[s]);
  if (f) fclose(f);
}
static int conv_any_key(void) {
  if (!cfg.conv) return 0; // (off unless turned on in Settings)
  if (!conv_loaded) conv_keys_load();
  for (int s = 0; s < CV_N; s++) if (conv_keys[s][0]) return 1;
  return 0;
}
// ----- the live theme preview: a small Library, in the colours chosen -----

// ----- your own accent: a colour wheel (hue round, saturation out) and a brightness slider -----
static int wheel_open;
static vita2d_texture *wheel_tex;
static void draw_wheel(void) {
  const int D = 220;
  if (!wheel_tex && (wheel_tex = tex_new(D, D))) {
    uint32_t *px = vita2d_texture_get_datap(wheel_tex);
    unsigned st = vita2d_texture_get_stride(wheel_tex) / 4;
    for (int y = 0; y < D; y++)
      for (int x = 0; x < D; x++) {
        float dx = x + .5f - D / 2.f, dy = y + .5f - D / 2.f, r = sqrtf(dx * dx + dy * dy) / (D / 2.f);
        float a = fminf(1, fmaxf(0, (1 - r) * D / 2.f)); // (a soft edge)
        unsigned c = hsv(atan2f(dy, dx) * 57.2958f, fminf(1, r), 1);
        px[y * st + x] = with_alpha(c, (int)(a * 255));
      }
    vita2d_texture_set_filters(wheel_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
  text(30, 44, TEXT, 26, "Your colour"); // (the background: the frame's clear colour already)
  text(30 + text_w(26, "Your colour") + 16, 44, FAINT, 13, "Touch the wheel  \u00b7  \u2190\u2192 hue  \u00b7  \u2191\u2193 colourfulness  \u00b7  L R brightness  \u00b7  \u25cb done");
  const float cx = 250, cy = 290, R = D / 2.f;
  if (wheel_tex) vita2d_draw_texture_tint(wheel_tex, cx - R, cy - R, hsv(0, 0, cfg.acc_v / 100.f));
  // the brightness slider
  const float sx = 420, sy = 180, sw = 30, sh = 220;
  for (int k = 0; k < 22; k++) rrect(sx, sy + k * 10, sw, 11, k == 0 || k == 21 ? 6 : 0, hsv(cfg.acc_h, cfg.acc_s / 100.f, 1 - k / 21.f * 0.75f));
  float ky = sy + (1 - (cfg.acc_v - 25) / 75.f) * sh;
  rrect(sx - 6, ky - 4, sw + 12, 8, 4, TEXT);
  // the knob on the wheel
  float a = cfg.acc_h / 57.2958f, rr = cfg.acc_s / 100.f * R;
  circle(cx + cosf(a) * rr, cy + sinf(a) * rr, 11, TEXT);
  circle(cx + cosf(a) * rr, cy + sinf(a) * rr, 8, ACC);
  // the result, on the things it colours
  float px = 520, py = 160;
  rrect(px, py, 380, 260, 20, SURF);
  text(px + 24, py + 40, TEXT, 20, "How it looks");
  rrect(px + 24, py + 64, 150, 40, 20, ACC);
  text_center(px + 99, py + 90, BG, 16, "\u2665 Favorite");
  rrect(px + 190, py + 64, 150, 40, 20, SURF2);
  text_center(px + 265, py + 90, ACC, 16, "\u2193 Offline");
  grad(px + 24, py + 124, 332, 60, ACC, 200, 0, 1);
  grad(px + 24, py + 124, 332, 60, ACC2, 0, 200, 1);
  rrect(px + 24, py + 204, 332, 8, 4, SURF2);
  rrect(px + 24, py + 204, 200, 8, 4, ACC);
  textf(px + 24, py + 244, FAINT, 13, "Hue %d\u00b0  \u00b7  colour %d%%  \u00b7  brightness %d%%", cfg.acc_h, cfg.acc_s, cfg.acc_v);
  // touch: on the wheel, the hue and colourfulness; on the slider, the brightness
  int ch = 0;
  if (in.touching) {
    float tx = in.tx, ty = in.ty, dx = tx - cx, dy = ty - cy, dist = sqrtf(dx * dx + dy * dy);
    if (in.down_x < sx - 20 && dist < R + 30) {
      cfg.acc_h = ((int)(atan2f(dy, dx) * 57.2958f) + 360) % 360;
      cfg.acc_s = (int)fminf(100, dist / R * 100);
      ch = 1;
    } else if (in.down_x >= sx - 20 && in.down_x < sx + sw + 30 && in.down_y > sy - 30 && in.down_y < sy + sh + 30) {
      cfg.acc_v = 25 + (int)(75 * (1 - fminf(1, fmaxf(0, (ty - sy) / sh))));
      ch = 1;
    }
  }
  unsigned held = in.now;
  if (held & SCE_CTRL_RIGHT) { cfg.acc_h = (cfg.acc_h + 2) % 360; ch = 1; }
  if (held & SCE_CTRL_LEFT) { cfg.acc_h = (cfg.acc_h + 358) % 360; ch = 1; }
  { // (a colour picked, the finger lifted: it ripples out over the screen from where it was picked)
    static int dragging; static unsigned rip_at; static float rip_x, rip_y;
    // (the D-pad and L/R held, changing it, count as the finger: let go, the same ripple)
    unsigned keys = held & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER);
    if ((in.touching && ch) || keys) dragging = 1;
    else if (dragging && !in.touching) { dragging = 0; rip_at = frame_no ? frame_no : 1; rip_x = cx + cosf(a) * rr; rip_y = cy + sinf(a) * rr; }
    if (rip_at && frame_no - rip_at < 34) {
      float p = (frame_no - rip_at) / 34.0f, e = 1 - (1 - p) * (1 - p);
      for (int g = 0; g < 3; g++) circle(rip_x, rip_y, 20 + e * 1100 - g * 40, with_alpha(ACC, (int)(34 * (1 - p))));
    } else rip_at = 0;
  }
  if (held & SCE_CTRL_UP) { cfg.acc_s = cfg.acc_s < 100 ? cfg.acc_s + 1 : 100; ch = 1; }
  if (held & SCE_CTRL_DOWN) { cfg.acc_s = cfg.acc_s > 0 ? cfg.acc_s - 1 : 0; ch = 1; }
  if (held & SCE_CTRL_RTRIGGER) { cfg.acc_v = cfg.acc_v < 100 ? cfg.acc_v + 1 : 100; ch = 1; }
  if (held & SCE_CTRL_LTRIGGER) { cfg.acc_v = cfg.acc_v > 25 ? cfg.acc_v - 1 : 25; ch = 1; }
  if (ch) apply_theme();
  if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS)) {
    sfx(SFX_CLOSE); wheel_open = 0; cfg_save();
    if (wheel_tex) { free_later(wheel_tex); wheel_tex = NULL; } // (its 190 KB of video memory back; made again if it's opened again)
  }
}

static int rw_open;
static void draw_rear_window(void);
static void rear_window_open(void);
static int rear_of(int right);
static const char *const REAR_SHORT[] = {"", "Both", "Scroll", "Swipe", "Volume", "Zoom", "Off"};
static int set_slide; // (a row's slide as Settings opens)
static float sb_snap = -1; // (the scroll bar let go: the section start it glides to)
// Clearing the thumbnail cache: thousands of files, off the screen's thread (it was a freeze of seconds).
// Each folder read again until a pass finds nothing (removing while reading can skip some).
static volatile int cache_clearing;
static void *cache_clear_main(void *arg) {
  char (*dirs)[600] = arg;
  for (int k = 0; k < 2; k++) {
    for (int pass = 0; pass < 4; pass++) {
      DIR *dd = opendir(dirs[k]);
      if (!dd) break;
      struct dirent *e; char p[900]; int n = 0;
      while ((e = readdir(dd))) { if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", dirs[k], e->d_name); if (sceIoRemove(p) >= 0) n++; }
      closedir(dd);
      if (!n) break;
    }
  }
  cache_clearing = 2; // (done: said on the screen's thread)
  return NULL;
}
// The storage ring on your card, drawn into a texture (twice its size, for smooth edges) and only again
// when what it shows changes: each part a raised band, lit from above and rounded across (a bevel), in
// its own pattern (pictures stripes, videos dots, comics a crosshatch, the app's data lines) so the parts
// read apart by more than their colour; the empty rest a track pressed in. The legend's swatches are
// the same bands, cut square.
static float ring_pat(int k, float x, float y) {
  switch (k) {
    case 0: return fmodf(x + y + 900, 9) < 4.0f ? 1 : 0;                                     // (stripes)
    case 1: { float u = fmodf(x + 900, 8) - 4, v = fmodf(y + 900, 8) - 4; return u * u + v * v < 4.0f ? 1 : 0; } // (dots)
    case 2: return fmodf(x - y + 900, 8) < 1.8f || fmodf(x + y + 900, 8) < 1.8f ? 1 : 0;     // (a crosshatch)
    default: return fmodf(y + 900, 6) < 2.0f ? 1 : 0;                                         // (lines)
  }
}
// (a part's colour at a point: its pattern lighter, then shaded by `lit` (0 dark .. 1 bright) and a shine)
static void ring_px(uint8_t *q, unsigned c, int k, float x, float y, float lit, float shine, float a) {
  float r = c & 255, g = (c >> 8) & 255, b = (c >> 16) & 255, p = ring_pat(k, x, y) * 0.2f;
  r += (255 - r) * p; g += (255 - g) * p; b += (255 - b) * p;
  float m = 0.55f + 0.6f * lit;
  r = r * m + 255 * shine; g = g * m + 255 * shine; b = b * m + 255 * shine;
  q[0] = (uint8_t)fminf(255, r); q[1] = (uint8_t)fminf(255, g); q[2] = (uint8_t)fminf(255, b); q[3] = (uint8_t)(255 * a);
}
static void store_ring(float cx, float cy, float ro, float ri, const int64_t *parts, int64_t tot, float rg, const unsigned *pc) {
  enum { SC = 2 };
  static vita2d_texture *t; static char key[160]; static int S;
  if (!t) { S = (int)((ro + 2) * 2 * SC); t = tex_new(S, S); if (!t) return; vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR); }
  char k2[160];
  snprintf(k2, sizeof k2, "%lld %lld %lld %lld %d %08x %08x %08x %08x", (long long)parts[0], (long long)parts[1], (long long)parts[2], (long long)parts[3], (int)(rg * 90), pc[0], pc[1], pc[2], pc[3]);
  if (strcmp(k2, key)) {
    strcpy(key, k2);
    uint8_t *d = vita2d_texture_get_datap(t); unsigned st = vita2d_texture_get_stride(t);
    float st_a[4], en_a[4], acc = 0; int np = 0;
    for (int k = 0; k < 4; k++) { float f = tot > 0 && parts[k] > 0 ? parts[k] / (float)tot : 0; st_a[k] = acc * rg; acc += f; en_a[k] = acc * rg; np += f > 0; }
    float R0 = ro * SC, R1 = ri * SC, mid = S / 2.0f, gap = np > 1 ? 2.2f * SC : 0;
    for (int py = 0; py < S; py++)
      for (int px = 0; px < S; px++) {
        uint8_t *q = d + py * st + px * 4;
        float dx = px + 0.5f - mid, dy = py + 0.5f - mid, r = sqrtf(dx * dx + dy * dy);
        float cov = fminf(1, fmaxf(0, fminf(R0 - r, r - R1) + 0.5f));
        if (cov <= 0) { q[0] = q[1] = q[2] = q[3] = 0; continue; }
        float ang = atan2f(dx, -dy); if (ang < 0) ang += 6.2832f;
        float f = ang / 6.2832f, tt = (r - R1) / (R0 - R1), ny = dy / (r + 0.01f);
        int seg = -1; float edge = 0;
        for (int k = 0; k < 4; k++) if (en_a[k] > st_a[k] && f >= st_a[k] && f < en_a[k]) { seg = k; edge = fminf(f - st_a[k], en_a[k] - f) * 6.2832f * r; }
        // (the track: pressed in, darker towards the top where the lip shades it)
        float tl = 0.10f + 0.10f * tt + 0.06f * ny;
        uint8_t tr[4] = {(uint8_t)(255 * tl * 0.5f), (uint8_t)(255 * tl * 0.3f), (uint8_t)(255 * tl * 0.4f), 255};
        if (seg < 0) { q[0] = tr[0]; q[1] = tr[1]; q[2] = tr[2]; q[3] = (uint8_t)(200 * cov); continue; }
        float ca = gap > 0 ? fminf(1, fmaxf(0, edge - gap / 2 + 0.5f)) : 1; // (the gap before the next part; one part alone: no seam)
        float bev = sinf(tt * 3.14159f), lit = 0.35f + 0.45f * bev - 0.25f * ny;
        float shine = powf(fmaxf(0, bev), 8) * 0.22f * fmaxf(0, -ny + 0.2f);
        uint8_t sp[4]; ring_px(sp, pc[seg], seg, px, py, lit, shine, 1);
        for (int c = 0; c < 3; c++) q[c] = (uint8_t)(tr[c] + (sp[c] - tr[c]) * ca);
        q[3] = (uint8_t)(255 * cov * (0.78f + 0.22f * ca));
      }
  }
  circle(cx, cy + 1.5f, ro + 1, RGBA(0, 0, 0, 60)); // (its shadow)
  vita2d_draw_texture_scale(t, cx - S / (2.0f * SC), cy - S / (2.0f * SC), 1.0f / SC, 1.0f / SC);
}
// (a legend's swatch: a part's band, square, size `w`)
static void store_swatch(int k, float x, float y, float w, unsigned c) {
  enum { SC = 2 };
  static vita2d_texture *t[4]; static unsigned made[4];
  int S = (int)(w * SC);
  if (!t[k]) { t[k] = tex_new(S, S); if (!t[k]) return; vita2d_texture_set_filters(t[k], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR); }
  if (made[k] != c) {
    made[k] = c;
    uint8_t *d = vita2d_texture_get_datap(t[k]); unsigned st = vita2d_texture_get_stride(t[k]);
    float rad = 5.0f * SC, h = S / 2.0f;
    for (int py = 0; py < S; py++)
      for (int px = 0; px < S; px++) {
        float dx = fmaxf(fabsf(px + 0.5f - h) - (h - rad), 0), dy = fmaxf(fabsf(py + 0.5f - h) - (h - rad), 0);
        float cov = fminf(1, fmaxf(0, rad - sqrtf(dx * dx + dy * dy) + 0.5f)), v = (py + 0.5f) / S;
        float bev = sinf(v * 3.14159f);
        ring_px(d + py * st + px * 4, c, k, px, py, 0.55f + 0.3f * bev - 0.25f * (v - 0.5f) * 2, powf(bev, 8) * 0.18f * (v < 0.5f), cov);
      }
  }
  vita2d_draw_texture_scale(t[k], x, y + 1, 1.0f / SC, 1.0f / SC);
}
static void draw_settings(void) {
  if (cache_clearing == 2) { cache_clearing = 0; say("Thumbnail cache cleared"); }
  if (!conv_loaded) conv_keys_load();
  char vconv[80];
  if (!cfg.conv) snprintf(vconv, sizeof vconv, "Off");
  else snprintf(vconv, sizeof vconv, "%s: %s", lv_conv_name(conv_sel), conv_keys[conv_sel][0] ? "key set" : "no key");
  char vtheme[48];
  snprintf(vtheme, sizeof vtheme, "%s", cfg.theme == NTHEMES + 1 ? "Custom (\u2715 colour)" : cfg.theme > 0 ? THEMES[cfg.theme - 1].name : "The vault's own");
  if (cfg.theme > 0) vtheme[0] = (char)toupper((unsigned char)vtheme[0]);
  if (rw_open) { draw_rear_window(); return; } // (Rear touchpad: its window)
  if (wheel_open) { draw_wheel(); return; }
  if (ro_open) { draw_reading_options(); return; } // (Reading comics: the reader's own panel)
  if (vo_open) { draw_view_options(); return; } // (Viewing: the full views' own panel)
  char vtext[16];
  snprintf(vtext, sizeof vtext, "%d%%", text_pct);
  char vstore[48];
  if (store_state == 0) store_measure();
  if (store_state != 2) snprintf(vstore, sizeof vstore, "Measuring\u2026");
  else { double mb = (store_vault + store_data) / 1048576.0; if (mb >= 1024) snprintf(vstore, sizeof vstore, "%.2f GB", mb / 1024); else snprintf(vstore, sizeof vstore, "%.0f MB", mb); }
  char vrear[64];
  snprintf(vrear, sizeof vrear, "L: %s \u00b7 R: %s", REAR_SHORT[rear_of(0)], REAR_SHORT[rear_of(1)]);
  char vview[48];
  snprintf(vview, sizeof vview, "%s · %s", VF_SHORT[cfg.ifit], VF_SHORT[cfg.vfit]);
  char v3[64];
  snprintf(v3, sizeof v3, cfg.volume > 100 ? "%d%% (louder)" : "%d%%", cfg.volume);
  char v4[16];
  if (cfg.sounds) snprintf(v4, sizeof v4, "%d%%", cfg.sounds); else snprintf(v4, sizeof v4, "Off");
  char vd[96] = "Off";
  if (pin.decoy_hash[0] && !decoy_session) { const char *nm = strrchr(pin.decoy_vault, '/'); snprintf(vd, sizeof vd, "→ %s", pin.decoy_vault[0] ? (nm ? nm + 1 : pin.decoy_vault) : "the vault list"); }
  enum { ST_SEARCH, ST_VOL, ST_SOUNDS, ST_DBL, ST_GLOW, ST_DRIVE, ST_WIFI, ST_PIN, ST_DECOY, ST_COVER, ST_TLOCK, ST_STATS, ST_CLEAN, ST_HEALTH, ST_THEME, ST_BGS, ST_SNDPACK, ST_CONV, ST_VAULT, ST_CACHE, ST_COMICS, ST_VIEW, ST_TEXT, ST_ACCPIC, ST_DUPES, ST_REAR, ST_AUTOROT, ST_DECOR, ST_OTAGS, ST_STORAGE, ST_SAVEQ, ST_DELPICS, ST_DELVIDS, ST_DELCOMICS, ST_DELALL, ST_RESET, ST_DATEDIV, ST_VPLAYER, ST_ECO, ST_EVEN, ST_N };
  struct { const char *name, *value, *hint; } rows[ST_N] = {
    {"Search", query[0] ? query : "", "Tags, names, categories and collections"},
    {"Video volume", v3, "← → to change; past 100% it's made louder than the video itself"},
    {"Interface sounds", v4, "The Vita's own clicks and chimes"},
    {"Double tap in the full view", cfg.dbltap ? "Heart" : "Zoom", "Zooms in, or gives it a heart"},
    {"Behind pictures", cfg.glow == 1 ? "Glow" : cfg.glow == 2 ? "Its colour" : cfg.glow == 3 ? "Its colour, fading" : "Black", "In the full view: black, the picture's colours glowing, or its main colour (\u2190\u2192)"},
    {"Google Drive", drive_signed_in() ? "Signed in" : "", "Keep this vault in step with your PC's, both ways"},
    {"Wi-Fi transfer", "", "Send pictures and videos from a phone or PC on the same Wi-Fi"},
    {"Lock with a PIN", !pin.on || decoy_session ? "Off" : pin.on_wake ? "On, and when it wakes" : "On, when it starts", pin.on ? "✕ a new PIN · ←→ when · □ turns it off" : "A PIN pad before anything shows"},
    {"Decoy PIN", vd, pin.on ? "Another PIN that opens a harmless vault (←→ which, □ off)" : "Needs the PIN lock on"},
    {"SELECT hides the app behind", cfg.hide ? "A calculator" : "A lock screen", cfg.hide ? "It calculates; SELECT again gets back (through the PIN pad, if there's a PIN), or your PIN and =" : "Date, clock and widgets; SELECT again comes back"},
    {"Touch lock", TL_NAMES[cfg.tlock & 3], "Hold L and R for a second: touch and buttons do nothing (again to unlock)"},
    {"Your stats", "", "What's here and how it's been looked at"},
    {"Clean up", "", "One at a time: swipe away what you don't want any more"},
    {"Health check", "", "What's wrong in the vault, and what can be put right"},
    {"Theme", vtheme, "The accent colour (\u2190\u2192): the vault's own, ten more, or your own"},
    {"Background", BGS[cfg.bgstyle].name, "\u2190\u2192: dark, black (OLED), midnight or plum"},
    {"Sound pack", SND_NAMES[cfg.sndpack], "The interface sounds (\u2190\u2192, a sound plays to hear them)"},
    {"Video conversion", vconv, cfg.conv ? "Big booru videos made 480p by a service for offline (your key; it sees the address) \u00b7 \u2190\u2192 Off or which \u00b7 \u2715 key \u00b7 \u25a1 remove" : "Off: \u2190\u2192 to turn it on (big booru videos made 480p by a service, for offline)"},
    {"Open another vault", "", "The vaults on the memory card"},
    {"Clear the thumbnail cache", "", "They're made again as you scroll"},
    {"Reading comics", cfg.cmode ? "Strip" : "Pages", "Pages or a strip, two pages side by side, portrait, page turns, direction, taps, the rear touchpad"},
    {"Viewing pictures and videos", vview, "Fit, fill, original size or fit width; landscape or portrait (in the full view: ↑ or the size button)"},
    {"Text size", vtext, "\u2190\u2192: smaller or bigger, everywhere"},
    {"Accent from the picture", cfg.accpic ? "On" : "Off", "The accent colour takes the picture's own, as you look through them"},
    {"Find duplicates", "", "The same picture more than once: one kept, the rest to the vault's trash"},
    {"Rear touchpad", vrear, "What each half of the back does: scroll, swipe, volume, zoom or nothing (\u2715 to choose)"},
    {"Turn tall pictures and videos", cfg.autorot ? "On" : "Off", "A tall picture or video turned to fill the screen, for the Vita held on its side"},
    {"Decorations", cfg.nodecor ? "Off" : cfg.eco ? "Off \u00b7 saver" : "On", "The little anime girls by empty screens and in corners, in the accent's colour (tap one)"},
    {"Your tags when saving", cfg.notags ? "Off" : "On", "After a save: pick tags you've given before or type new ones (yours come first)"},
    {"Storage used", vstore, "What the app takes on the card \u00b7 \u2715 the Library, largest files first"},
    {"Save quality", cfg.wfull ? "Original" : "Vita-sized", "Saves kept as the original file, or made Vita-sized (smaller, quicker)"},
    {"Delete all pictures", "", "Every picture in this vault to its _trash (✕ twice)"},
    {"Delete all videos", "", "Every video in this vault to its _trash (✕ twice)"},
    {"Delete all comics", "", "Every comic page in this vault to its _trash (✕ twice)"},
    {"Delete everything in the vault", "", "All of it to the vault's _trash (✕ twice)"},
    {"Reset the app", "", "Its settings, PIN, keys, favourites and caches gone: as if never opened (the vault stays) (✕ twice)"},
    {"Date labels", cfg.datediv ? "On" : "Off", "Newest or Oldest first: a small label where each day, week or month begins"},
    {"Video player", cfg.vsys ? "System" : "Smooth", "MP4s: Smooth plays them through the Vita's H.264 hardware frame by frame; System is the Vita's own player"},
    {"Battery saver", cfg.eco ? "On" : "Off", "The usual clock speeds, no decorations or glow, idle sooner, nothing fetched ahead"},
    {"Even motion", cfg.uneven ? "Off" : "On", "Videos of 24, 25 or 30 pictures a second kept in step with the screen's 60: no judder in what moves"},
  };
  // (which rows have been changed from how the app starts: their value in the accent, a touch bolder;
  //  the others' in grey, just saying what it is)
  int changed[ST_N] = {0};
  changed[ST_SEARCH] = query[0] != 0; changed[ST_VOL] = cfg.volume != 100; changed[ST_SOUNDS] = cfg.sounds != 70;
  changed[ST_DBL] = cfg.dbltap != 0; changed[ST_GLOW] = cfg.glow != 0; changed[ST_DRIVE] = drive_signed_in();
  changed[ST_PIN] = pin.on && !decoy_session; changed[ST_DECOY] = pin.decoy_hash[0] && !decoy_session; changed[ST_COVER] = cfg.hide != 0;
  changed[ST_TLOCK] = (cfg.tlock & 3) != 0; changed[ST_THEME] = cfg.theme != 0; changed[ST_BGS] = cfg.bgstyle != 0;
  changed[ST_SNDPACK] = cfg.sndpack != 0; changed[ST_CONV] = cfg.conv != 0;
  changed[ST_COMICS] = cfg.cmode || cfg.corient || cfg.canim || cfg.cdir || cfg.ctap || cfg.cdbl || cfg.cback || cfg.cspread;
  changed[ST_VIEW] = cfg.ifit || cfg.iorient || cfg.vfit || cfg.vorient; changed[ST_TEXT] = text_pct != 100;
  changed[ST_ACCPIC] = cfg.accpic != 0; changed[ST_REAR] = cfg.rear_l || cfg.rear_r; changed[ST_AUTOROT] = cfg.autorot != 0;
  changed[ST_DECOR] = cfg.nodecor != 0; changed[ST_OTAGS] = cfg.notags != 0; changed[ST_SAVEQ] = cfg.wfull != 0; changed[ST_ECO] = cfg.eco != 0; changed[ST_EVEN] = cfg.uneven != 0;
  // In sections, each with a header: the rows in the order shown (set_sel stays a row's ST_ id)
  static const signed char ORDER[] = {
    -1, ST_ECO, ST_THEME, ST_BGS, ST_DECOR, ST_TEXT, ST_SNDPACK, ST_SOUNDS, ST_GLOW, ST_DBL,
    -2, ST_VIEW, ST_AUTOROT, ST_VOL, ST_VPLAYER, ST_EVEN, ST_REAR,
    -6, ST_COMICS,
    -3, ST_PIN, ST_DECOY, ST_COVER, ST_TLOCK,
    -4, ST_DRIVE, ST_WIFI, ST_CONV,
    -5, ST_SEARCH, ST_DATEDIV, ST_OTAGS, ST_SAVEQ, ST_STORAGE, ST_STATS, ST_CLEAN, ST_DUPES, ST_HEALTH, ST_VAULT, ST_CACHE,
    -7, ST_DELPICS, ST_DELVIDS, ST_DELCOMICS, ST_DELALL, ST_RESET,
  };
  static int set_init;
  if (!set_init) { set_init = 1; set_sel = ST_ECO; } // (the first row shown)
  static const char *const SECT[] = {"Appearance", "Playback", "Privacy", "Sync and sources", "Library", "Comics", "App data"};
  static const char *const SECT_ICON[] = {"sec_sliders", "sec_play", "sec_lock", "sec_wifi", "sec_photos", "sec_book", "sec_xmark"}; // (18 px, filled: drawn at their size)
  enum { NORD = sizeof ORDER / sizeof *ORDER };
  const int rh = 58, hh = 40, top = 112, room = H - BAR - top + 8, PCARD_H = 112;
  float ypos[NORD], total = PCARD_H; // (your card first, above the rows)
  int at = 0;
  for (int k = 0; k < NORD; k++) { ypos[k] = total; total += ORDER[k] < 0 ? hh : rh; if (ORDER[k] == set_sel) at = k; }
  // (the chosen row kept in sight, its section's header too when it's the first)
  // (only while going by the D-pad: a touch or the stick scrolls freely, the choice stays where it is)
  static int set_follow = 1;
  float want = at <= 1 ? 0 : ypos[at] - (at > 0 && ORDER[at - 1] < 0 ? hh : 0); // (the first row: up to the very top, your card too)
  if (set_follow && ypos[at] + rh - set_scroll > room) set_scroll = ypos[at] + rh - room;
  if (set_follow && want < set_scroll) set_scroll = want;
  float fy = -1;
  // (the preview has a column of its own at the right while Theme or Background is chosen: the rows
  //  narrow smoothly to make room, so it never covers their values)
  static float rw_now = 0;
  int pv = 0; // (no preview column: the rows keep their width, and the screen stays light)
  float rw_want = pv ? W - 60 - 262 : W - 60;
  if (rw_now < 1) rw_now = rw_want;
  rw_now += (rw_want - rw_now) * ease(0.3f);
  if (fabsf(rw_want - rw_now) < 0.5f) rw_now = rw_want;
  const int RW = (int)rw_now - 12; // (room for the scroll bar)
  { // your card, at the top of the list (scrolls with it): the vault, its size, your streak, and where the room goes (a ring) the vault, its size, your streak, and where the room goes (a ring)
    // (beside it, at its right, the same card smaller: Switch vault, back to the vault picker)
    const float SWW = 176, px = 30, py = top + 4 - set_scroll, pw = RW - SWW - 10, ph = PCARD_H - 16;
    if (py + ph > top - 10) {
    { // the switch card: the same glass, a disc of the accent with a light heart folder in it, its words
      float sx = px + pw + 10;
      static unsigned sw_at;
      int held = in.touching && !in.moved && in.down_x >= sx && in.down_x < sx + SWW && in.down_y >= py && in.down_y < py + ph && in.down_y > top;
      float sq = held ? 2 : 0;
      glass(sx + sq, py + sq, SWW - 2 * sq, ph - 2 * sq, 0);
      float u = sw_at ? (frame_no - sw_at) / 14.0f : 1, pop = u < 1 ? 1 + 0.25f * sinf(u * 3.14159f) : 1;
      circle(sx + 38, py + ph / 2, 24 * pop, ACC); circle(sx + 38, py + ph / 2 - 8, 15 * pop, RGBA(255, 255, 255, 50));
      // (the folder light, its heart dark: as the vault card's dark heart beside it)
      icon_sc("fd_heart", sx + 38, py + ph / 2 + 1, 0.95f * pop, RGBA(255, 242, 247, 255));
      heart(sx + 38, py + ph / 2 + 5.5f * pop, 7 * pop, with_alpha(BG, 255));
      text(sx + 70, py + 44, TEXT, 17, "Switch");
      text(sx + 70, py + 64, TEXT, 17, "vault");
      icon_sc("chev_r", sx + SWW - 18, py + ph / 2, 0.8f, FAINT);
      if (hit((int)sx, (int)py, (int)SWW, (int)ph) && in.tap_y > top && in.tap_y < H - BAR) {
        sw_at = frame_no ? frame_no : 1; sfx(SFX_OPEN);
        views_save_async(); resume_save(); find_vaults(); screen = S_PICK; return;
      }
    }
    glass(px, py, pw, ph, 0);
    // (the accent as an avatar, a heart in it)
    circle(px + 38, py + ph / 2, 24, ACC); circle(px + 38, py + ph / 2 - 8, 15, RGBA(255, 255, 255, 50));
    heart(px + 38, py + ph / 2 + 1, 8, with_alpha(BG, 255)); // (cut out in the background's colour)
    const char *vn = strrchr(cfg.vault, '/'); vn = vn ? vn + 1 : cfg.vault[0] ? cfg.vault : "Your vault";
    const float tw0 = 210; // (the words' room: the ring right after them, nothing wasted)
    text_fit(px + 72, py + 32, TEXT, 18, vn, (int)tw0);
    char l2[80]; snprintf(l2, sizeof l2, "%d items  \u00b7  %d day%s in a row", vault.n, cfg.streak_n, cfg.streak_n == 1 ? "" : "s");
    text_fit(px + 72, py + 54, DIM, 13, l2, (int)tw0);
    if (cfg.streak_n >= 2) icon("flame", px + 72 + fminf(text_w(13, l2), tw0) + 12, py + 50, ACC);
    text(px + 72, py + 76, FAINT, 11, "Tap for your stats and achievements \u203a");
    if (hit((int)px, (int)py, (int)pw, (int)ph) && in.tap_y > top && in.tap_y < H - BAR) { sfx(SFX_OPEN); stats_back = S_SETTINGS; stats_open_at = frame_no ? frame_no : 1; screen = S_STATS; return; }
    // the ring: pictures, videos, comics, the app's own data
    if (store_state == 0) store_measure();
    float rcx = px + 72 + tw0 + 58, rcy = py + ph / 2, ro = 38, ri = 25;
    int64_t parts[4] = {store_kind[0], store_kind[1], store_kind[2], store_data}, tot = 0;
    for (int k = 0; k < 4; k++) tot += parts[k] > 0 ? parts[k] : 0;
    unsigned pc[4] = {with_alpha(ACC, 255), RGBA(90, 160, 240, 255), RGBA(240, 170, 70, 255), RGBA(176, 164, 174, 255)};
    const char *pn[4] = {"Pictures", "Videos", "Comics", "App data"};
    static unsigned ring_at; if (!ring_at || store_state != 2) ring_at = frame_no;
    float rg = fminf(1, (frame_no - ring_at) / 30.0f); rg = 1 - (1 - rg) * (1 - rg) * (1 - rg); // (it fills round as it opens)
    store_ring(rcx, rcy, ro, ri, parts, store_state == 2 ? tot : 0, rg, pc);
    char tb[24]; double gb = tot / 1073741824.0;
    if (store_state != 2) snprintf(tb, sizeof tb, "…"); else if (gb >= 1) snprintf(tb, sizeof tb, "%.1f", gb); else snprintf(tb, sizeof tb, "%.0f", tot / 1048576.0);
    text_center((int)rcx, (int)rcy + 4, TEXT, 17, tb);
    text_center((int)rcx + 1, (int)rcy + 4, TEXT, 17, tb);
    text_center((int)rcx, (int)rcy + 16, DIM, 10, store_state != 2 ? "" : gb >= 1 ? "GB" : "MB");
    // (the legend: two by two, each a swatch of its band, its name, and under it its size and share)
    float lx0 = rcx + ro + 22, colw = (px + pw - 14 - lx0) / 2;
    for (int k = 0; k < 4; k++) {
      float lx = lx0 + (k % 2) * colw, ly = py + 16 + (k / 2) * 38;
      store_swatch(k, lx, ly, 22, pc[k]);
      text_fit((int)lx + 30, (int)ly + 11, TEXT, 13, pn[k], (int)colw - 34);
      char lb[48]; double mb = parts[k] / 1048576.0; int pct = tot > 0 ? (int)(parts[k] * 100.0 / tot + 0.5) : 0;
      if (store_state != 2) snprintf(lb, sizeof lb, "…");
      else if (mb >= 1024) snprintf(lb, sizeof lb, "%.1f GB  ·  %d%%", mb / 1024, pct);
      else snprintf(lb, sizeof lb, "%.0f MB  ·  %d%%", mb, pct);
      text_fit((int)lx + 30, (int)ly + 26, DIM, 11, lb, (int)colw - 34);
    }
  }
  }
  for (int k = 0; k < NORD; k++) {
    int y = top + (int)ypos[k] - (int)set_scroll;
    if (y + rh < top - 10 || y > H - BAR) continue;
    if (ORDER[k] < 0) {
      int sct = -ORDER[k] - 1;
      { float g = 0.5f + 0.5f * sinf(frame_no * 0.05f + sct); // (each section's icon on a disc, a soft glow of the accent round it, pulsing; nothing changes size)
        float gy = y + hh - 16;
        for (int k = 4; k >= 1; k--) circle(46, gy, 4 + k * 4, with_alpha(ACC, (int)((8 + 12 * g) * (5 - k) / 4))); // (no disc: only a glow behind the mark)
        icon(SECT_ICON[sct], 46, gy, ACC); }
      { // (its name in the accent, bold: drawn twice, a pixel apart)
        int sw = text_w(17, SECT[sct]) + 1;
        text(70, y + hh - 8, ACC, 17, SECT[sct]); text(71, y + hh - 8, ACC, 17, SECT[sct]);
        vita2d_draw_rectangle(70 + sw + 12, y + hh - 15, 30 + RW - (82 + sw), 1, with_alpha(ACC, 60));
      }
      continue;
    }
    int r = ORDER[k];
    // (opening Settings: the rows slide in from the right, one after another)
    { static unsigned seen_at, opened; if (frame_no - seen_at > 2) opened = frame_no; seen_at = frame_no;
      float u = fminf(1, fmaxf(0, (frame_no - opened - k * 1.2f) / 14.0f)); u = 1 - (1 - u) * (1 - u) * (1 - u);
      (void)u; set_slide = 0; } // (no slide on opening: they start where they belong)
    if (r == set_sel) { // (newly chosen: the glass swells out from the row's middle into place)
      static int was_sel = -1; static unsigned sel_at;
      if (was_sel != set_sel) { was_sel = set_sel; sel_at = frame_no; }
      float u = fminf(1, (frame_no - sel_at) / 9.0f), e = 1 - (1 - u) * (1 - u) * (1 - u), ins = (1 - e) * 8;
      rrect(30 + set_slide, y, RW, 54, 14, SURF);
      glass(30 + set_slide + ins * 2, y + ins * 0.5f, RW - ins * 4, 54 - ins, 0);
    }
    else rrect(30 + set_slide, y, RW, 54, 14, SURF);
    if (r == set_sel) fy = y;
    int vw = rows[r].value[0] ? text_w(18, rows[r].value) + 24 : 0;
    { // (each row's icon at its left: its own colour when it's on, red on the ones that delete)
      static const char *const ROW_ICON[ST_N] = {
        [ST_SEARCH] = "search", [ST_VOL] = "speaker", [ST_SOUNDS] = "bell", [ST_DBL] = "tap", [ST_GLOW] = "glow",
        [ST_DRIVE] = "cloud", [ST_WIFI] = "wifi", [ST_PIN] = "lock", [ST_DECOY] = "eye_off", [ST_COVER] = "calc",
        [ST_TLOCK] = "tlock", [ST_STATS] = "stats", [ST_CLEAN] = "swipe", [ST_HEALTH] = "pulse", [ST_THEME] = "palette",
        [ST_BGS] = "layers", [ST_SNDPACK] = "note", [ST_CONV] = "convert", [ST_VAULT] = "folder", [ST_CACHE] = "eraser",
        [ST_COMICS] = "book", [ST_VIEW] = "vf_fit", [ST_TEXT] = "textsize", [ST_ACCPIC] = "drop", [ST_DUPES] = "stack",
        [ST_REAR] = "touchpad", [ST_AUTOROT] = "rotate", [ST_DECOR] = "star", [ST_OTAGS] = "tag", [ST_STORAGE] = "sdcard",
        [ST_SAVEQ] = "save", [ST_DELPICS] = "image", [ST_DELVIDS] = "film", [ST_DELCOMICS] = "book", [ST_DELALL] = "trash",
        [ST_RESET] = "refresh", [ST_DATEDIV] = "calendar", [ST_VPLAYER] = "clip", [ST_ECO] = "eco", [ST_EVEN] = "film",
      };
      int del = r == ST_DELPICS || r == ST_DELVIDS || r == ST_DELCOMICS || r == ST_DELALL || r == ST_RESET;
      // (an option that's on: its icon in its own colour, chosen or not, the leaf green, the lock gold,
      //  the bell yellow...; chosen but off: bright; else dim)
      const char *rv = rows[r].value;
      int row_on = !strncmp(rv, "On", 2) || (r == ST_ECO && cfg.eco) || (r == ST_SOUNDS && cfg.sounds > 0)
                || (r == ST_DRIVE && rv[0]) || ((r == ST_DECOY || r == ST_TLOCK) && rv[0] && strncmp(rv, "Off", 3))
                || (r == ST_CONV && cfg.conv) || (r == ST_DBL && cfg.dbltap) || (r == ST_SAVEQ && cfg.wfull)
                || (r == ST_REAR && (rear_of(0) != 6 || rear_of(1) != 6));
      unsigned on_col;
      switch (r) {
        case ST_ECO: on_col = RGBA(92, 206, 112, 255); break;     // (a green leaf)
        case ST_PIN: on_col = RGBA(246, 196, 76, 255); break;     // (a gold lock)
        case ST_SOUNDS: on_col = RGBA(255, 170, 64, 255); break;  // (an amber bell)
        case ST_DRIVE: on_col = RGBA(102, 180, 255, 255); break;  // (a sky-blue cloud)
        case ST_DECOY: on_col = RGBA(176, 138, 246, 255); break;  // (a violet eye)
        case ST_TLOCK: on_col = RGBA(255, 128, 72, 255); break;   // (orange)
        case ST_CONV: on_col = RGBA(72, 206, 190, 255); break;    // (teal)
        case ST_ACCPIC: on_col = RGBA(240, 110, 200, 255); break; // (a magenta drop)
        case ST_DBL: on_col = RGBA(255, 105, 150, 255); break;    // (a pink tap: hearts)
        case ST_SAVEQ: on_col = RGBA(132, 142, 255, 255); break;  // (indigo: kept as they are)
        case ST_REAR: on_col = RGBA(170, 220, 80, 255); break;    // (lime)
        case ST_AUTOROT: on_col = RGBA(96, 214, 236, 255); break; // (cyan)
        case ST_DECOR: on_col = RGBA(255, 222, 90, 255); break;   // (a yellow star)
        case ST_OTAGS: on_col = RGBA(255, 132, 112, 255); break;  // (a coral tag)
        case ST_DATEDIV: on_col = RGBA(242, 98, 98, 255); break;  // (a red calendar)
        default: on_col = ACC;
      }
      unsigned ic = del ? RGBA(255, 110, 110, 255) : row_on ? on_col : r == set_sel ? TEXT : DIM;
      float ix = 62 + set_slide, iy = y + 27;
      if (r == ST_ECO && cfg.eco) { float sw = sinf(frame_no * 0.06f); ix += sw * 1.5f; iy -= fabsf(sw); } // (on, its leaf sways a little, as in a breeze)
      if (r == ST_ECO && cfg.eco) { ix = roundf(ix); iy = roundf(iy); }
      if (ROW_ICON[r] && row_on && !del) // (on: the icon itself filled with its colour, its lines a deeper shade of it)
        icon_filled(ROW_ICON[r], ix, iy, on_col, mix_col(on_col, RGBA(30, 10, 20, 255), 0.55f));
      else if (ROW_ICON[r]) icon(ROW_ICON[r], ix, iy, ic); // (moved, never scaled: sharp)
    }
    text_fit(86 + set_slide, y + 24, TEXT, 18, rows[r].name, RW - 80 - (vw ? 60 : 0));
    text_fit(86 + set_slide, y + 45, FAINT, 14, rows[r].hint, RW - 80 - vw); // (cut short of the value)
    if (rows[r].value[0]) {
      // (a value just changed: a burst of the accent behind it, the words popping, a ring going out)
      static char prevv[ST_N][24]; static unsigned tog_at[ST_N];
      if (strncmp(prevv[r], rows[r].value, 23)) { if (prevv[r][0]) tog_at[r] = frame_no ? frame_no : 1; snprintf(prevv[r], sizeof prevv[r], "%s", rows[r].value); }
      int vw0 = text_w(18, rows[r].value), vcx = 30 + set_slide + RW - 24 - vw0 / 2;
      // (a value just changed: a pill of the accent sweeps open behind it and fades, and the new value
      //  rises into place as it comes in)
      float vu = 1, vrise = 0; int va = 255;
      if (tog_at[r] && frame_no - tog_at[r] < 16) {
        float u = (frame_no - tog_at[r]) / 16.0f, e = 1 - (1 - u) * (1 - u) * (1 - u);
        float pw = (vw0 + 28) * (0.4f + 0.6f * e);
        rrect_round(vcx - pw / 2, y + 12, pw, 30, 15, with_alpha(ACC, (int)(120 * (1 - u))));
        vu = fminf(1, u * 2); vrise = (1 - vu) * (1 - vu) * 10; va = (int)(255 * vu);
      } else tog_at[r] = 0;
      int vx = 30 + set_slide + RW - 24 - text_w(18, rows[r].value);
      int is_on = !strcmp(rows[r].value, "On"), is_off = !strcmp(rows[r].value, "Off");
      if (is_on || is_off) {
        // an on/off: a switch whose knob slides across on a spring, a little past and back
        static float kp[ST_N], kv[ST_N]; static int kinit[ST_N];
        if (!kinit[r]) { kinit[r] = 1; kp[r] = is_on; }
        kv[r] = (kv[r] + ((is_on ? 1.0f : 0.0f) - kp[r]) * 0.09f * ft) * decay(0.74f);
        kp[r] += kv[r] * ft;
        const float sw = 50, shh = 28, sx0 = 30 + set_slide + RW - 24 - sw, sy0 = y + 13;
        float kpos = fminf(1.12f, fmaxf(-0.12f, kp[r])), on_mix = fminf(1, fmaxf(0, kp[r]));
        rrect_round(sx0, sy0, sw, shh, shh / 2, mix_col(SURF2, ACC, on_mix));
        rrect_round(sx0 + 2, sy0 + 1, sw - 4, shh * 0.45f, shh * 0.22f, with_alpha(TEXT, 18));
        float kx = sx0 + shh / 2 + kpos * (sw - shh);
        circle(kx, sy0 + shh / 2 + 1.5f, shh / 2 - 3, RGBA(0, 0, 0, 80));
        circle(kx, sy0 + shh / 2, shh / 2 - 3, RGBA(250, 246, 248, 255));
      }
      else if (changed[r]) { unsigned vc = mix_col(TEXT, ACC, 0.45f); text(vx + 1, y + 34 + vrise, with_alpha(vc, 110 * va / 255), 18, rows[r].value); text(vx, y + 34 + vrise, with_alpha(vc, va), 18, rows[r].value); }
      else text(vx, y + 34 + vrise, with_alpha(DIM, va * ((DIM >> 24) & 255) / 255), 18, rows[r].value);
      (void)vu;
    }
    if (hit(30, y, RW, 54) && in.tap_y > top && in.tap_y < H - BAR && in.down_x <= W - 42) { set_sel = r; in.pressed |= SCE_CTRL_CROSS; }
  }
  if (fy >= 0) focus_ring(30, fy, RW, 54);
  vita2d_draw_rectangle(0, 0, W, top - 4, BG);
  { // (the title as a logo, filling its row beside the girl: a soft drop in the accent's shade, the
    //  word, a heart for the i's dot, a stroke under it and the count beneath)
    const int ty = 66;
    page_title(30, ty, "Settings", 4, 1, 255); // (picker.c: the Wi-Fi and Drive pages' titles too)
    textf(31, ty + 36, FAINT, 14, "%d items%s", vault.n, vault.untraceable ? "  ·  Untraceable" : "");
  }
  // (the girl with the peace sign, all of her in the title row at the right, her animation playing)
  vita2d_set_clip_rectangle(0, 0, W, top - 4);
  vita2d_enable_clipping();
  decor_draw(DEC_PEACE, W - 104, top - 4, 106, 235);
  vita2d_disable_clipping();
  // (a scroll bar beside the rows, the sections' starts marked on it. A finger on it drags it, a light
  //  pull onto each section's mark as it passes, the section's name in a bubble beside it; let go, it
  //  settles on the nearest section)
  static int sb_drag, sb_last_sec = -1;
  if (total > room) {
    const float bt = top + 20, bh2 = H - 28 - bt; // (as long as it can be: the title row to the screen's foot, beside the tab bar; fixed whether that's tucked or not)
    float span = total - room;
    if (in.touching && !sb_drag && in.down_x > W - 42 && in.down_y > top && frame_no - in.down_frame < 2) { sb_drag = 1; sb_last_sec = -1; }
    int sec_k = -1; // (the section the bar is in)
    if (sb_drag && in.touching) {
      float f = fminf(fmaxf((in.ty - bt - 15) / (bh2 - 30), 0), 1);
      set_scroll = f * span; // (straight where the finger is: no pull onto the sections, no settling after)
    }
    if (sb_drag && !in.touching) sb_drag = 0;
    for (int k = 0; k < NORD; k++) if (ORDER[k] < 0 && fminf(ypos[k], span) <= set_scroll + 1) sec_k = k;
    if (sb_drag && sec_k != sb_last_sec) { if (sb_last_sec >= 0) sfx(SFX_TICK); sb_last_sec = sec_k; }
    tube_bar(W - 33, bt, bh2, set_scroll / span, sb_drag, sb_drag && sec_k >= 0 ? SECT[-ORDER[sec_k] - 1] : NULL);
  }
  // touch and the left stick scroll, whatever row they're over; a flick keeps going
  static float set_v;
  if (sb_drag || sb_snap >= 0) set_follow = 0;
  if (sb_snap >= 0) { set_scroll += (sb_snap - set_scroll) * ease(0.25f); if (fabsf(sb_snap - set_scroll) < 0.5f) { set_scroll = sb_snap; sb_snap = -1; } }
  if (in.touching && in.down_y > top && in.down_x <= W - 42) { set_scroll -= in.drag_dy; set_v = 0; sb_snap = -1; if (in.moved) set_follow = 0; }
  if (in.flicked && in.down_y > top && in.down_x <= W - 42) { set_v = -in.fvy * 1.4f; set_follow = 0; }
  if (fabsf(in.ly) > 0.05f) { set_scroll += in.ly * 14 * ft; set_follow = 0; }
  set_scroll += set_v * ft;
  set_v *= decay(0.93f);
  { static float last_ss; chrome_follow(set_scroll - last_ss, set_scroll); last_ss = set_scroll; } // (the tab bar tucks as it scrolls down)
  if (set_scroll < 0) { set_scroll = 0; set_v = 0; }
  if (set_scroll > total - room) { set_scroll = total - room > 0 ? total - room : 0; set_v = 0; }
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) {
    int step = (in.pressed & SCE_CTRL_DOWN) ? 1 : -1, k = at;
    if (!set_follow) {
      // (scrolled away: the D-pad picks up from the first row in sight)
      k = -1;
      for (int j = 0; j < NORD && k < 0; j++) if (ORDER[j] >= 0 && ypos[j] >= set_scroll - 4) k = j;
      if (k < 0) k = at;
      set_sel = ORDER[k];
    } else {
      do k = (k + step + NORD) % NORD; while (ORDER[k] < 0);
      set_sel = ORDER[k];
    }
    set_follow = 1;
  }
  if (in.tap && in.tap_y > top) set_follow = 0; // (a row tapped: it's where it is, no jump)
  // the theme (or background) chosen: a little Library, in its colours, to see it before leaving
  int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
  int cross = (in.pressed & SCE_CTRL_CROSS) != 0, square = (in.pressed & SCE_CTRL_SQUARE) != 0;
  if (cross) d = d ? d : 1;
  if (decoy_session && (set_sel == ST_PIN || set_sel == ST_DECOY) && (d || square || cross)) { sfx_nope(); say("Not available"); d = square = cross = 0; }
  if (square && set_sel == ST_PIN && pin.on) { sfx(SFX_CLOSE); pin.on = 0; pin.decoy_hash[0] = 0; pin_save(); say("PIN lock off"); }
  if (square && set_sel == ST_CONV && conv_keys[conv_sel][0]) { conv_keys[conv_sel][0] = 0; conv_keys_save(); sfx(SFX_CLOSE); say("Key removed"); }
  if (square && set_sel == ST_DECOY && pin.decoy_hash[0]) { sfx(SFX_CLOSE); pin.decoy_hash[0] = 0; pin_save(); say("Decoy PIN off"); }
  if (d) {
    switch (set_sel) {
      case ST_SEARCH: if (cross && !ime_open) ime_start(2, "Search tags, names, categories", query, 0); break;
      case ST_VOL: cfg.volume += d * 10; if (cfg.volume > 150) cfg.volume = 150; if (cfg.volume < 0) cfg.volume = 0; break;
      case ST_DBL: cfg.dbltap = !cfg.dbltap; sfx_toggle(cfg.dbltap); break;
      case ST_GLOW: cfg.glow = (cfg.glow + (d < 0 ? 3 : 1)) % 4; sfx(SFX_TOGGLE); break;
      case ST_SOUNDS: cfg.sounds += d * 10; if (cfg.sounds > 100) cfg.sounds = 0; if (cfg.sounds < 0) cfg.sounds = 100; sfx_volume(cfg.sounds); sfx(SFX_TOGGLE); break;
      case ST_DRIVE: if (cross) { sfx(SFX_OPEN); open_drive(S_SETTINGS); return; } break;
      case ST_PIN:
        if (cross && !ime_open) { ime_number = 1; ime_start(12, "A new PIN (4 to 6 digits)", "", 1); }
        else if (!cross && pin.on) { pin.on_wake = !pin.on_wake; sfx_toggle(pin.on_wake); pin_save(); }
        break;
      case ST_DECOY:
        if (!pin.on) { sfx_nope(); say("Turn the PIN lock on first"); break; }
        if (cross && !ime_open) { ime_number = 1; ime_start(13, "The decoy PIN (not the real one)", "", 1); }
        else if (!cross) {
          // which vault it opens: the others on the card, in turn
          find_vaults();
          int cur = -1;
          for (int k = 0; k < nfound; k++) if (!strcmp(found[k], pin.decoy_vault)) cur = k;
          for (int t = 0; t < nfound; t++) {
            cur = (cur + d + nfound) % nfound;
            if (strcmp(found[cur], vault.root)) break;
          }
          if (nfound && strcmp(found[cur], vault.root)) { snprintf(pin.decoy_vault, sizeof pin.decoy_vault, "%s", found[cur]); pin_save(); sfx(SFX_TOGGLE); }
          else say("Put a second vault on the card for the decoy to open");
        }
        break;
      case ST_STATS: if (cross) { sfx(SFX_OPEN); stats_back = S_SETTINGS; stats_open_at = frame_no ? frame_no : 1; screen = S_STATS; return; } break;
      case ST_WIFI: if (cross) { sfx(SFX_OPEN); wf_return = S_SETTINGS; wf_last[0] = 0; screen = S_WIFI; return; } break;
      case ST_VAULT: if (cross) { views_save_async(); resume_save(); find_vaults(); screen = S_PICK; return; } break;
      case ST_THEME:
        if (cross && cfg.theme == NTHEMES + 1) { sfx(SFX_OPEN); wheel_open = 1; break; }
        cfg.theme = (cfg.theme + d + NTHEMES + 2) % (NTHEMES + 2); apply_theme(); cfg_save(); sfx(SFX_TOGGLE); break;
      case ST_BGS: cfg.bgstyle = (cfg.bgstyle + d + 4) % 4; apply_theme(); cfg_save(); sfx(SFX_TOGGLE); break;
      case ST_SNDPACK: cfg.sndpack = (cfg.sndpack + d + 4) % 4; sfx_pack(SND_PACKS[cfg.sndpack]); cfg_save(); sfx(SFX_SAVED); break;
      case ST_CONV:
        // (←→ go round Off and the services; ✕ on a service asks for its key)
        if (cross && cfg.conv && !ime_open) { char t[120]; snprintf(t, sizeof t, "Your %s API key (from %s)", lv_conv_name(conv_sel), lv_conv_site(conv_sel)); ime_start(17, t, "", 0); }
        else {
          int at = cfg.conv ? conv_sel + 1 : 0;
          at = (at + d + CV_N + 1) % (CV_N + 1);
          cfg.conv = at > 0;
          if (at) conv_sel = at - 1;
          cfg_save();
          sfx(SFX_TOGGLE);
        }
        break;
      case ST_COMICS: if (cross || d) { sfx(SFX_OPEN); ro_open = 1; ro_in_book = 0; ro_sel = 0; } break;
      case ST_VIEW: if (cross || d) { view_options_open(0); } break;
      case ST_TEXT: {
        static const int P[] = {90, 100, 112, 125};
        int at = 1;
        for (int k = 0; k < 4; k++) if (P[k] == text_pct) at = k;
        if (!d && cross) d = 1;
        at = (at + d + 4) % 4;
        cfg.tscale = text_pct = P[at];
        cfg_save(); sfx(SFX_TOGGLE);
        break;
      }
      case ST_DUPES: if (cross) { sfx(SFX_OPEN); screen = S_DUPES; return; } break;
      case ST_REAR: if (cross || d) { rear_window_open(); return; } break;
      case ST_AUTOROT: if (cross || d) { cfg.autorot = !cfg.autorot; sfx_toggle(cfg.autorot); cfg_save(); } break;
      case ST_DATEDIV: if (cross || d) { cfg.datediv = !cfg.datediv; sfx_toggle(cfg.datediv); cfg_save(); } break;
      case ST_VPLAYER: if (cross || d) { extern int lv_video_sys_only; cfg.vsys = !cfg.vsys; lv_video_sys_only = cfg.vsys; sfx_toggle(cfg.vsys); cfg_save(); say(cfg.vsys ? "MP4s: the system player (from the next video)" : "MP4s: smooth, through the H.264 hardware (from the next video)"); } break;
      case ST_EVEN: if (cross || d) { cfg.uneven = !cfg.uneven; lv_video_even = !cfg.uneven; sfx_toggle(!cfg.uneven); cfg_save(); } break;
      case ST_DECOR: if (cross || d) { cfg.nodecor = !cfg.nodecor; sfx_toggle(!cfg.nodecor); cfg_save(); } break;
      case ST_OTAGS: if (cross || d) { cfg.notags = !cfg.notags; sfx_toggle(!cfg.notags); cfg_save(); } break;
      case ST_DELPICS: case ST_DELVIDS: case ST_DELCOMICS: case ST_DELALL:
        if (cross && delete_confirmed()) {
          // (picked out, then the list closed up at once; the index and the files by the saving thread)
          unsigned char *drop = calloc(vault.n + 1, 1);
          for (int i = 0; drop && i < vault.n; i++) {
            const LvItem *it = &vault.items[i];
            int comic = is_comic(i), video = is_video(it) || is_gif(it);
            drop[i] = set_sel == ST_DELALL || (set_sel == ST_DELCOMICS && comic) || (set_sel == ST_DELVIDS && video && !comic) || (set_sel == ST_DELPICS && !video && !comic);
          }
          int ok = drop != NULL, n = drop ? vault_drop(drop, &ok) : 0, r = ok ? 0 : -1;
          free(drop);
          char m[80]; snprintf(m, sizeof m, r == 0 ? "%d deleted" : "The index couldn't be written", n);
          say(m); sfx(r == 0 ? SFX_DELETE : SFX_ERROR);
          if (n) library_shrank();
        } break;
      case ST_RESET:
        if (cross && delete_confirmed()) { // (the app's own folder emptied, then closed: it starts as new)
          saver_flush(); // (nothing of the app's left being written into it after)
          rm_tree(DATA, 0);
          sfx(SFX_DELETE);
          sceKernelExitProcess(0);
        } break;
      case ST_ECO: if (cross || d) { cfg.eco = !cfg.eco; apply_power(cfg.eco); apply_theme(); sfx_toggle(cfg.eco); cfg_save(); say(cfg.eco ? "Battery saver on" : "Battery saver off: full speed"); } break;
      case ST_SAVEQ: if (cross || d) { cfg.wfull = !cfg.wfull; sfx_toggle(cfg.wfull); cfg_save(); } break;
      case ST_STORAGE: if (cross) { // (the Library, its largest files first; measured again for it)
        sfx(SFX_OPEN); store_state = 0; store_measure(); cfg.sort = 10; cfg_save(); refilter(); screen = S_LIBRARY; say("Largest files first");
      } break;
      case ST_ACCPIC: if (cross || d) { cfg.accpic = !cfg.accpic; if (!cfg.accpic) apply_theme(); cfg_save(); sfx_toggle(cfg.accpic); } break;
      case ST_CACHE:
        if (cross) {
          if (cache_clearing) { sfx_nope(); say("Still clearing\u2026"); break; }
          static char dirs[2][600];
          snprintf(dirs[0], sizeof dirs[0], "%s", cache_dir); snprintf(dirs[1], sizeof dirs[1], DATA "/cache/web"); // (and the Browser's previews)
          cache_clearing = 1;
          pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64 * 1024);
          if (pthread_create(&t, &at, cache_clear_main, dirs) == 0) { pthread_detach(t); say("Clearing the thumbnail cache\u2026"); }
          else { cache_clear_main(dirs); }
        }
        break;
      case ST_COVER: cfg.hide = !cfg.hide; sfx_toggle(cfg.hide); break;
      case ST_TLOCK: cfg.tlock = (cfg.tlock + d + 4) & 3; sfx(SFX_TOGGLE); break;
      case ST_CLEAN: if (cross) { sfx(SFX_OPEN); clean_open(); return; } break;
      case ST_HEALTH: if (cross) { sfx(SFX_OPEN); hc.done = 0; screen = S_HEALTH; return; } break;
    }
    cfg_save();
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_TAB); screen = S_LIBRARY; }
  draw_bar();
}
