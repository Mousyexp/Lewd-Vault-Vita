// Settings, the live theme preview, the accent wheel.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- settings -----
static void shows_changed(void); // (shows.c)
static void debrid_open(void), draw_debrid(void), tmdb_open(void), draw_tmdb(void); // (debrid_ui.c, tmdb_ui.c)
static int debrid_shown(void), debrid_row_on(void), tmdb_shown(void), tmdb_row_on(void); static const char *debrid_row(void), *tmdb_row(void);
static float set_scroll;
// The conversion services' keys (yours: ux0:data/LWDV00001/convert_keys.txt, "<service>\t<key>" a line;
// never in the app or its sources). Used for offline copies made smaller elsewhere (web.c, conv_main).
static char conv_keys[CV_N][2048];
static int conv_loaded, conv_sel;
static void conv_keys_load(void) {
  conv_loaded = 1;
  Lines f = kept_lines(DATA "/convert_keys.txt");
  char ln[300];
  while (line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t');
    if (!t) continue;
    int s = atoi(ln);
    if (s >= 0 && s < CV_N) snprintf(conv_keys[s], sizeof conv_keys[s], "%s", t + 1);
  }
  lines_end(&f);
}
static void conv_keys_save(void) {
  MemF f = {0};
  for (int s = 0; s < CV_N; s++) if (conv_keys[s][0]) mf_printf(&f, "%d\t%s\n", s, conv_keys[s]);
  file_save(DATA "/convert_keys.txt", &f);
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
  const int D = 220, wx = 14, wy = 12, ww = W - 28, wh = H - 24;
  WINDOW(119, GO_BACK, wx, wy, ww, wh);
  popup_alone(120, win_up);
  rrect(wx, wy, ww, wh, 26, SURF);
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
  title(38, 56, TEXT, 28, "Your colour");
  text(38 + title_w(28, "Your colour") + 16, 56, FAINT, 13, "Touch the wheel  \u00b7  \u2194 hue  \u00b7  \u2195 colourfulness  \u00b7  \u24c1 \u24c7 brightness  \u00b7  \u25cb done");
  const float cx = 250, cy = 290, R = D / 2.f, turn_in = win_item(0);
  if (wheel_tex) { // (it turns into its place as the window opens)
    const float s = 0.82f + 0.18f * turn_in;
    if (turn_in < 1) vita2d_draw_texture_tint_scale_rotate(wheel_tex, cx, cy, s, s, (1 - turn_in) * -1.4f, with_alpha(hsv(0, 0, cfg.acc_v / 100.f), (int)(255 * turn_in)));
    else vita2d_draw_texture_tint(wheel_tex, cx - R, cy - R, hsv(0, 0, cfg.acc_v / 100.f));
  }
  // the brightness slider
  const float sx = 420, sy = 180, sw = 30, sh = 220;
  rrect_round(sx - 1, sy - 1, sw + 2, sh + 2, 9, with_alpha(TEXT, 60));
  shade_box(sx, sy, sw, sh, 8, 0, sh, hsv(cfg.acc_h, cfg.acc_s / 100.f, 1), hsv(cfg.acc_h, cfg.acc_s / 100.f, 0.25f));
  // (its knob and the wheel's on springs: a tap far off sends them there, a finger dragging has them right under it)
  static Spring kx, ky, kv;
  static unsigned k_seen;
  const float a = cfg.acc_h / 57.2958f, rr = cfg.acc_s / 100.f * R, k_to[3] = {cosf(a) * rr, sinf(a) * rr, (1 - (cfg.acc_v - 25) / 75.f) * sh};
  if (fresh(&k_seen)) { kx = (Spring){0, 0}; ky = (Spring){0, 0}; kv = (Spring){sh, 0}; }
  spring(&kx, k_to[0], 0.55f, 1, 0.1f); spring(&ky, k_to[1], 0.55f, 1, 0.1f); spring(&kv, k_to[2], 0.55f, 1, 0.1f);
  const int on_wheel = in.touching && in.down_x < sx - 20, on_slide = in.touching && !on_wheel && in.down_x < sx + sw + 30;
  const float kg = follow_from(key_of(37, 0, 0), 0, on_wheel, 0.4f), sg = follow_from(key_of(37, 0, 1), 0, on_slide, 0.4f);
  {
    SOFT(1);
    rrect(sx - 6 - 2 * sg, sy + kv.x - 4 - sg, sw + 12 + 4 * sg, 8 + 2 * sg, 4 + sg, TEXT);
    circle(cx + kx.x, cy + ky.x + 1.5f, 12 + 6 * kg, RGBA(0, 0, 0, 70));
    circle(cx + kx.x, cy + ky.x, 11 + 6 * kg, TEXT); // (bigger while a finger's on it, so it's seen round the finger)
    circle(cx + kx.x, cy + ky.x, 8 + 5 * kg, ACC);
  }
  // the result, on the things it colours
  float px = 520, py = 160;
  const float look = win_item(3);
  GROUP(30 * (1 - look), 0, 1, 0, 0, look);
  rrect(px, py, 380, 260, 20, SURF2);
  title(px + 24, py + 40, TEXT, 22, "How it looks");
  rrect(px + 24, py + 64, 150, 40, 20, ACC);
  text_center(px + 99, py + 90, BG, 16, "\u2665 Favorite");
  rrect(px + 190, py + 64, 150, 40, 20, mix_col(SURF2, TEXT, 0.08f));
  text_center(px + 265, py + 90, ACC, 16, "\u2193 Offline");
  grad(px + 24, py + 124, 332, 60, ACC, 200, 0, 1);
  grad(px + 24, py + 124, 332, 60, ACC2, 0, 200, 1);
  rrect(px + 24, py + 204, 332, 8, 4, mix_col(SURF2, TEXT, 0.1f));
  rrect(px + 24, py + 204, 332 * (0.25f + 0.35f * (1 + wave(0.02f, 0))), 8, 4, ACC);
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
  unsigned held = in.now | stick_dir();
  if (held & SCE_CTRL_RIGHT) { cfg.acc_h = (cfg.acc_h + 2) % 360; ch = 1; }
  if (held & SCE_CTRL_LEFT) { cfg.acc_h = (cfg.acc_h + 358) % 360; ch = 1; }
  { // (a colour picked, the finger lifted: it ripples out over the screen from where it was picked)
    static int dragging; static unsigned rip_at; static float rip_x, rip_y;
    // (the D-pad and L/R held, changing it, count as the finger: let go, the same ripple)
    unsigned keys = held & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER);
    if ((in.touching && ch) || keys) dragging = 1;
    else if (dragging && !in.touching) { dragging = 0; rip_at = now_at(); rip_x = cx + k_to[0]; rip_y = cy + k_to[1]; }
    const float p = run(rip_at, 38);
    if (rip_at && p < 1) {
      GROUP_NONE(); CLIP(wx, wy, wx + ww, wy + wh);
      for (int g = 0; g < 3; g++) circle(rip_x, rip_y, fmaxf(1, 20 + cv_out2(p) * 1100 - g * 40), with_alpha(ACC, (int)(34 * (1 - p))));
    } else rip_at = 0;
  }
  if (held & SCE_CTRL_UP) { cfg.acc_s = cfg.acc_s < 100 ? cfg.acc_s + 1 : 100; ch = 1; }
  if (held & SCE_CTRL_DOWN) { cfg.acc_s = cfg.acc_s > 0 ? cfg.acc_s - 1 : 0; ch = 1; }
  if (held & SCE_CTRL_RTRIGGER) { cfg.acc_v = cfg.acc_v < 100 ? cfg.acc_v + 1 : 100; ch = 1; }
  if (held & SCE_CTRL_LTRIGGER) { cfg.acc_v = cfg.acc_v > 25 ? cfg.acc_v - 1 : 25; ch = 1; }
  if (ch) apply_theme();
  win_done(26);
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS)) || (in.tap && (in.tap_y < wy || in.tap_y > wy + wh))) {
    sfx(SFX_CLOSE); wheel_open = 0; cfg_save();
    if (wheel_tex) { free_later(wheel_tex); wheel_tex = NULL; } // (its 190 KB of video memory back; made again if it's opened again)
  }
}

static int rw_open;
static void draw_rear_window(void);
static void rear_window_open(void);
static int closed_any(void); static void closed_open(void); // (closed_ui.c)
static int rear_of(int right);
static const char *const REAR_SHORT[] = {"", "Both", "Scroll", "Swipe", "Volume", "Zoom", "Off"};
// Clearing the thumbnail cache: thousands of files, off the screen's thread (it was a freeze of seconds)
static volatile int cache_clearing;
static void clear_rest(int ms) { (void)ms; card_rest(0); } // (asked for: as fast as it goes, but for a video)
static void *cache_clear_main(void *arg) {
  (void)arg;
  LvShelf *s = shelf_take();
  if (s) lv_shelf_empty(s);
  shelf_give(s);
  lv_card_empty(SHELF_DIR, NULL, clear_rest); // (the other vaults')
  lv_card_empty(CARDS.dir, NULL, clear_rest);
  lv_card_empty(PREVIEWS.dir, NULL, clear_rest);
  lv_card_empty(LOOPS.dir, NULL, clear_rest);
  lv_card_empty(WLOOPS.dir, NULL, clear_rest);
  lv_card_empty(STRIPS.dir, NULL, clear_rest);
  lv_card_empty(READY.dir, NULL, clear_rest);
  lv_card_empty(SUBS_DIR, NULL, clear_rest);
  lv_card_empty(DATA "/cache", "tints.txt", clear_rest); // (older versions')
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
// It's painted a few rows a frame (all at once was a frame lost), then swept round from its top by drawing more and more
// of it: nothing is painted again for that.
static void ring_slice(vita2d_texture *t, float cx, float cy, float r, float u) { // (a square picture's part from its top round to u, 0 to 1)
  enum { N = 48 };
  if (u <= 0) return;
  const int n = u >= 1 ? N : (int)ceilf(u * N);
  vita2d_texture_vertex *v = vita2d_pool_memalign((n + 1) * 2 * sizeof *v, 16);
  if (!v) return;
  for (int k = 0; k <= n; k++) {
    const float an = 6.2831853f * fminf(k / (float)N, u), s = sinf(an), c = cosf(an), q = 0.5f / fmaxf(fabsf(s), fabsf(c)); // (out to the picture's edge)
    v[k * 2] = (vita2d_texture_vertex){cx, cy, 0.5f, 0.5f, 0.5f};
    v[k * 2 + 1] = (vita2d_texture_vertex){cx + s * q * 2 * r, cy - c * q * 2 * r, 0.5f, 0.5f + s * q, 0.5f - c * q};
  }
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, (size_t)(n + 1) * 2, 0xFFFFFFFFu);
}
static int store_ring(float cx, float cy, float ro, float ri, const int64_t *parts, int64_t tot, float rg, const unsigned *pc) { // (1 once it's all painted)
  enum { SC = 2, ROWS = 14 };
  static vita2d_texture *tt[2]; static char key[160]; static unsigned col[4]; static int S, row, again; static unsigned from; // (the track; the parts on it. row: the next to be painted; again: only in other colours, over what's there)
  if (!tt[1]) {
    S = (int)((ro + 2) * 2 * SC);
    for (int k = 0; k < 2; k++) {
      if (!tt[k]) tt[k] = tex_new(S, S);
      if (!tt[k]) return 0;
      vita2d_texture_set_filters(tt[k], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    key[0] = 0;
  }
  char k2[160];
  snprintf(k2, sizeof k2, "%lld %lld %lld %lld %lld", (long long)parts[0], (long long)parts[1], (long long)parts[2], (long long)parts[3], (long long)tot);
  if (strcmp(k2, key) || memcmp(col, pc, sizeof col)) { again = !strcmp(k2, key) && (again || row >= S); strcpy(key, k2); memcpy(col, pc, sizeof col); row = 0; from = drawn_no; }
  if (row < S && (drawn_no - from > 2 || from < 3)) { // (once the GPU is done with what it was)
    live();
    float st_a[4], en_a[4], acc = 0; int np = 0;
    for (int k = 0; k < 4; k++) { float f = tot > 0 && parts[k] > 0 ? parts[k] / (float)tot : 0; st_a[k] = acc; acc += f; en_a[k] = acc; np += f > 0; }
    float R0 = ro * SC, R1 = ri * SC, mid = S / 2.0f, gap = np > 1 ? 2.2f * SC : 0;
    const int end = row + ROWS < S ? row + ROWS : S;
    for (int py = row; py < end; py++)
      for (int px = 0; px < S; px++) {
        uint8_t *track = (uint8_t *)vita2d_texture_get_datap(tt[0]) + py * vita2d_texture_get_stride(tt[0]) + px * 4, *d = vita2d_texture_get_datap(tt[1]); const unsigned st = vita2d_texture_get_stride(tt[1]);
        uint8_t *q = d + py * st + px * 4;
        float dx = px + 0.5f - mid, dy = py + 0.5f - mid, r = sqrtf(dx * dx + dy * dy);
        float cov = fminf(1, fmaxf(0, fminf(R0 - r, r - R1) + 0.5f));
        if (cov <= 0) { q[0] = q[1] = q[2] = q[3] = track[0] = track[1] = track[2] = track[3] = 0; continue; }
        float ang = atan2f(dx, -dy); if (ang < 0) ang += 6.2832f;
        float f = ang / 6.2832f, tt = (r - R1) / (R0 - R1), ny = dy / (r + 0.01f);
        int seg = -1; float edge = 0;
        for (int k = 0; k < 4; k++) if (en_a[k] > st_a[k] && f >= st_a[k] && f < en_a[k]) { seg = k; edge = fminf(f - st_a[k], en_a[k] - f) * 6.2832f * r; }
        // (the track: pressed in, darker towards the top where the lip shades it)
        float tl = 0.10f + 0.10f * tt + 0.06f * ny;
        uint8_t tr[4] = {(uint8_t)(255 * tl * 0.5f), (uint8_t)(255 * tl * 0.3f), (uint8_t)(255 * tl * 0.4f), 255};
        track[0] = tr[0]; track[1] = tr[1]; track[2] = tr[2]; track[3] = (uint8_t)(200 * cov);
        if (seg < 0) { q[0] = tr[0]; q[1] = tr[1]; q[2] = tr[2]; q[3] = 0; continue; }
        float ca = gap > 0 ? fminf(1, fmaxf(0, edge - gap / 2 + 0.5f)) : 1; // (the gap before the next part; one part alone: no seam)
        float bev = sinf(tt * 3.14159f), lit = 0.35f + 0.45f * bev - 0.25f * ny;
        float shine = powf(fmaxf(0, bev), 8) * 0.22f * fmaxf(0, -ny + 0.2f);
        uint8_t sp[4]; ring_px(sp, pc[seg], seg, px, py, lit, shine, 1);
        for (int c = 0; c < 3; c++) q[c] = (uint8_t)(tr[c] + (sp[c] - tr[c]) * ca);
        q[3] = (uint8_t)(255 * cov * (0.78f + 0.22f * ca));
      }
    row = end;
  }
  circle(cx, cy + 1.5f, ro + 1, RGBA(0, 0, 0, 60)); // (its shadow)
  if (row < S && !again) return 0;
  vita2d_draw_texture_scale(tt[0], cx - S / (2.0f * SC), cy - S / (2.0f * SC), 1.0f / SC, 1.0f / SC);
  ring_slice(tt[1], cx, cy, S / (2.0f * SC), rg);
  return 1;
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
  PN0();
  if (cache_clearing == 2) { cache_clearing = 0; say("Thumbnail cache cleared"); }
  if (!conv_loaded) conv_keys_load();
  char vconv[80];
  if (!cfg.conv) snprintf(vconv, sizeof vconv, "Off");
  else snprintf(vconv, sizeof vconv, "%s: %s", lv_conv_name(conv_sel), conv_keys[conv_sel][0] ? "key set" : "no key");
  char vtheme[48];
  snprintf(vtheme, sizeof vtheme, "%s", cfg.theme == NTHEMES + 1 ? "Custom (\u2715 colour)" : cfg.theme > 0 ? THEMES[cfg.theme - 1].name : "The vault's own");
  if (cfg.theme > 0) vtheme[0] = (char)toupper((unsigned char)vtheme[0]);
  if (rw_open) { draw_rear_window(); return; } // (Rear touchpad: its window)
  if (debrid_shown()) { draw_debrid(); return; }
  if (tmdb_shown()) { draw_tmdb(); return; }
  if (wheel_open) { draw_wheel(); return; }
  if (ro_open) { draw_reading_options(); return; } // (Reading comics: the reader's own panel)
  if (vo_open) { draw_view_options(); return; } // (Viewing: the full views' own panel)
  char vtext[16];
  snprintf(vtext, sizeof vtext, "%d%%", text_pct);
  char vstore[48], vplay[256];
  if (*lv_video_told()) snprintf(vplay, sizeof vplay, "Last: %s%s%s", lv_video_told(), *lv_video_order() ? " \u00b7 " : "", lv_video_order()); // (what to send along when one doesn't play well)
  else snprintf(vplay, sizeof vplay, "MP4s: Smooth is the app's own, frame by frame; System is the Vita's own player");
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
  enum { ST_SEARCH, ST_VOL, ST_SOUNDS, ST_DBL, ST_GLOW, ST_DRIVE, ST_WIFI, ST_PIN, ST_DECOY, ST_COVER, ST_TLOCK, ST_STATS, ST_CLEAN, ST_HEALTH, ST_THEME, ST_BGS, ST_SNDPACK, ST_CONV, ST_VAULT, ST_CACHE, ST_COMICS, ST_VIEW, ST_TEXT, ST_ACCPIC, ST_DUPES, ST_REAR, ST_ORIENT, ST_DECOR, ST_OTAGS, ST_STORAGE, ST_SAVEQ, ST_DELPICS, ST_DELVIDS, ST_DELCOMICS, ST_DELALL, ST_RESET, ST_DATEDIV, ST_VPLAYER, ST_ECO, ST_EVEN, ST_LOOPS, ST_SHOWS, ST_SUBS, ST_DEBRID, ST_TMDB, ST_CLOSED, ST_N };
  struct { const char *name, *value, *hint; } rows[ST_N] = {
    {"Search", query[0] ? query : "", "Tags, names, categories and collections"},
    {"Video volume", v3, "↔ to change; past 100% it's made louder than the video itself"},
    {"Interface sounds", v4, "The Vita's own clicks and chimes"},
    {"Double tap in the full view", cfg.dbltap ? "Heart" : "Zoom", "Zooms in, or gives it a heart"},
    {"Behind pictures", cfg.glow == 1 ? "Glow" : cfg.glow == 2 ? "Its colour" : cfg.glow == 3 ? "Its colour, fading" : "Black", "In the full view: black, the picture's colours glowing, or its main colour (\u2194)"},
    {"Google Drive", !drive_here() ? "" : cfg.dauto ? "Syncs by itself" : "Signed in", "Keep this vault in step with your PC's, both ways"},
    {"Wi-Fi transfer", "", "Send pictures and videos from a phone or PC on the same Wi-Fi"},
    {"Lock with a PIN", !pin.on || decoy_session ? "Off" : pin.on_wake ? "On, and when it wakes" : "On, when it starts", pin.on ? "✕ a new PIN · ↔ when · □ turns it off" : "A PIN pad before anything shows"},
    {"Decoy PIN", vd, pin.on ? "Another PIN that opens a harmless vault (↔ which, □ off)" : "Needs the PIN lock on"},
    {"Ⓔ hides the app behind", cfg.hide ? "A calculator" : "A lock screen", cfg.hide ? "It calculates; Ⓔ again gets back (through the PIN pad, if there's a PIN), or your PIN and =" : "Date, clock and widgets; Ⓔ again comes back"},
    {"Touch lock", TL_NAMES[cfg.tlock & 3], "Hold Ⓛ and Ⓡ for a second: touch and buttons do nothing (again to unlock)"},
    {"Your stats", "", "What's here and how it's been looked at"},
    {"Clean up", "", "One at a time: swipe away what you don't want any more"},
    {"Health check", "", "What's wrong in the vault, and what can be put right"},
    {"Theme", vtheme, "The accent colour (\u2194): the vault's own, ten more, or your own"},
    {"Background", BGS[cfg.bgstyle].name, "\u2194: dark, black (OLED), midnight or plum"},
    {"Sound pack", SND_NAMES[cfg.sndpack], "The interface sounds (\u2194, a sound plays to hear them)"},
    {"Video conversion", vconv, cfg.conv ? "Booru videos over 720p made the Vita's size by a service for offline (your key; it sees the address) \u00b7 \u2194 Off or which \u00b7 \u2715 key \u00b7 \u25a1 remove" : "Off: \u2194 to turn it on (booru videos over 720p made the Vita's size by a service, for offline)"},
    {"Open another vault", "", "The vaults on the memory card"},
    {"Clear the thumbnail cache", "", "They're made again as you scroll"},
    {"Reading comics", cfg.cmode ? "Strip" : "Pages", "Pages or a strip, two pages side by side, portrait, page turns, direction, taps, the rear touchpad"},
    {"Viewing pictures and videos", vview, "Fit, fill, original size or fit width (in the full view: \u21e7 or the size button)"},
    {"Text size", vtext, "\u2194: smaller or bigger, everywhere"},
    {"Accent from the picture", cfg.accpic ? "On" : "Off", "The accent colour takes the picture's own, as you look through them"},
    {"Find duplicates", "", "The same picture more than once: one kept, the rest to the vault's trash"},
    {"Rear touchpad", vrear, "What each half of the back does: scroll, swipe, volume, zoom or nothing (\u2715 to choose)"},
    {"Orientation", VOR_SHORT[cfg.iorient], cfg.iorient == VOR_AUTO ? "Tall pictures and videos upright, for the Vita held on its side; wide ones across" : cfg.iorient ? "All pictures and videos upright, for the Vita held on its side" : "All pictures and videos across \u00b7 \u2194: Auto (tall ones upright) or Portrait"},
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
    {"Video player", cfg.vsys ? "System" : "Smooth", vplay},
    {"Battery saver", cfg.eco ? "On" : "Off", "The usual clock speeds, no decorations or glow, idle sooner, nothing fetched ahead"},
    {"Smooth motion", cfg.motion ? "Off" : "On", cfg.motion ? "Videos exactly as they were made, 24, 25 or 30 pictures a second" : "A video's own pictures, kept in step with the screen: no judder"},
    {"Moving previews", cfg.eco ? "Off \u00b7 saver" : cfg.oneprev ? "Chosen one" : "All in sight", loops_say()},
    {"Banners and stories", cfg.noshows ? "Off" : "On", "Episodes: each show's score and story from AniList and HentaiMama (sent its name), its banner from them or hstream.moe"},
    {"Subtitles", cfg.nosubs ? "Off" : "On", "An episode's own, where its source has them in a file: HStream, Hentaverse (while it plays: CC over the bar)"},
    {"Debrid", debrid_row(), "Torrents through your own account: the service, its key, quality, size, language and more"},
    {"TMDB key", tmdb_row(), "Shows' real logos from The Movie Database, with your own free key"},
    {"Closed by itself", closed_any() ? closed_when : "Not noted", closed_any() ? closed_line[0] ? closed_line : closed_did[0] : "Should the app ever close by itself, where it happened is said here: that helps to put it right"},
  };
  PN("settings: what's set");
  // (which rows have been changed from how the app starts: their value in the accent, a touch bolder;
  //  the others' in grey, just saying what it is)
  int changed[ST_N] = {0};
  changed[ST_SEARCH] = query[0] != 0; changed[ST_VOL] = cfg.volume != 100; changed[ST_SOUNDS] = cfg.sounds != 70;
  changed[ST_DBL] = cfg.dbltap != 0; changed[ST_GLOW] = cfg.glow != 0; changed[ST_DRIVE] = drive_here();
  changed[ST_PIN] = pin.on && !decoy_session; changed[ST_DECOY] = pin.decoy_hash[0] && !decoy_session; changed[ST_COVER] = cfg.hide != 0;
  changed[ST_TLOCK] = (cfg.tlock & 3) != 0; changed[ST_THEME] = cfg.theme != 0; changed[ST_BGS] = cfg.bgstyle != 0;
  changed[ST_SNDPACK] = cfg.sndpack != 0; changed[ST_CONV] = cfg.conv != 0; changed[ST_DEBRID] = debrid_row_on(); changed[ST_TMDB] = tmdb_row_on();
  changed[ST_COMICS] = cfg.cmode || cfg.corient || cfg.canim || cfg.cdir || cfg.ctap || cfg.cdbl || cfg.cback || cfg.cspread;
  changed[ST_VIEW] = cfg.ifit || cfg.vfit; changed[ST_TEXT] = text_pct != 100;
  changed[ST_ACCPIC] = cfg.accpic != 0; changed[ST_REAR] = cfg.rear_l || cfg.rear_r; changed[ST_ORIENT] = cfg.iorient != 0;
  changed[ST_DECOR] = cfg.nodecor != 0; changed[ST_OTAGS] = cfg.notags != 0; changed[ST_SAVEQ] = cfg.wfull != 0; changed[ST_ECO] = cfg.eco != 0; changed[ST_EVEN] = cfg.motion != 0; changed[ST_LOOPS] = cfg.oneprev != 0; changed[ST_SHOWS] = cfg.noshows != 0; changed[ST_SUBS] = cfg.nosubs != 0;
  // In sections, each with a header: the rows in the order shown (set_sel stays a row's ST_ id)
  static const signed char ORDER[] = {
    -1, ST_ECO, ST_THEME, ST_BGS, ST_DECOR, ST_TEXT, ST_SNDPACK, ST_SOUNDS, ST_GLOW, ST_DBL,
    -2, ST_VIEW, ST_ORIENT, ST_VOL, ST_VPLAYER, ST_EVEN, ST_LOOPS, ST_SUBS, ST_REAR,
    -6, ST_COMICS,
    -3, ST_PIN, ST_DECOY, ST_COVER, ST_TLOCK,
    -4, ST_DEBRID, ST_TMDB, ST_SHOWS, ST_DRIVE, ST_WIFI, ST_CONV,
    -5, ST_SEARCH, ST_DATEDIV, ST_OTAGS, ST_SAVEQ, ST_STORAGE, ST_STATS, ST_CLEAN, ST_DUPES, ST_HEALTH, ST_VAULT, ST_CACHE,
    -7, ST_CLOSED, ST_DELPICS, ST_DELVIDS, ST_DELCOMICS, ST_DELALL, ST_RESET,
  };
  static int set_init;
  if (!set_init) { set_init = 1; set_sel = ST_ECO; } // (the first row shown)
  static const char *const SECT[] = {"Appearance", "Playback", "Privacy", "Sync and sources", "Library", "Comics", "App data"};
  static const char *const SECT_ICON[] = {"sec_sliders", "sec_play", "sec_lock", "sec_wifi", "sec_photos", "sec_book", "sec_xmark"}; // (18 px, filled: drawn at their size)
  enum { NORD = sizeof ORDER / sizeof *ORDER };
  const int rh = 58, hh = 40, top = 112, room = H - BAR - top - 6, PCARD_H = 112; // (the chosen row, its ring too, rests clear of the tab bar)
  float ypos[NORD], total = PCARD_H; // (your card first, above the rows)
  static unsigned set_seen;
  const int came = fresh(&set_seen); // (Settings just opened)
  int at = 0;
  for (int k = 0; k < NORD; k++) { ypos[k] = total; total += ORDER[k] < 0 ? hh : rh; if (ORDER[k] == set_sel) at = k; }
  // (the chosen row's kept in sight, its section's header too when it's the first: the list glides there under the
  //  light, which waits where the row will be. Only while going by the D-pad: a touch or the stick scrolls freely,
  //  the choice stays where it is)
  static int set_follow = 1;
  static float set_to, set_v; static Spring set_go; // (where the list is going; what's left of a flick)
  const float hi = fmaxf(0, total - room);
  if (set_follow) {
    const float want = at <= 1 ? 0 : ypos[at] - (ORDER[at - 1] < 0 ? hh : 0); // (the first row: up to the very top, your card too)
    if (ypos[at] + rh - set_to > room) set_to = ypos[at] + rh - room;
    if (want < set_to) set_to = want;
    set_to = floorf(fminf(fmaxf(set_to, 0), hi));
    if (came) { set_scroll = set_to; set_go.v = 0; }
    set_go.x = set_scroll; set_scroll = spring(&set_go, set_to, 0.26f, 1, 0.1f);
    set_v = 0;
  } else { set_to = set_scroll; set_go.v = 0; }
  const float at_y = floorf(set_scroll + 0.5f);
  const int RW = W - 72; // (room for the scroll bar)
  GROUP_AS(list, grp_with(0, at_y - set_scroll, 1, 0, 0, 1)); // (the list moves by fractions of a pixel, and rests on whole ones)
  { // your card, at the top of the list (scrolls with it): the vault, its size, your streak, and where the room goes (a ring)
    // (beside it, at its right, the same card smaller: Switch vault, back to the vault picker)
    const float SWW = 176, px = 30, py = top + 4 - at_y, pw = RW - SWW - 10, ph = PCARD_H - 16;
    const int under = in.touching && !in.moved && in.down_y > top && in.down_y >= py && in.down_y < py + ph; // (a finger on one of the two)
    if (py + ph > top - 10) {
    { // the switch card: the same glass, a disc of the accent with a light heart folder in it, its words
      float sx = px + pw + 10;
      GROUP(0, 0, sink(key_of(38, 1, 0), under && in.down_x >= sx && in.down_x < sx + SWW), sx + SWW / 2, py + ph / 2, 1);
      glass(sx, py, SWW, ph, 0);
      circle(sx + 38, py + ph / 2, 24, ACC); gloss(sx + 38, py + ph / 2, 24, RGBA(255, 255, 255, 80));
      // (the folder light, its heart dark: as the vault card's dark heart beside it)
      icon_sc("fd_heart", sx + 38, py + ph / 2 + 1, 0.95f, RGBA(255, 242, 247, 255));
      heart(sx + 38, py + ph / 2 + 5.5f, 7, with_alpha(BG, 255));
      text(sx + 70, py + 44, TEXT, 17, "Switch");
      text(sx + 70, py + 64, TEXT, 17, "vault");
      icon_sc("chev_r", sx + SWW - 18, py + ph / 2, 0.8f, FAINT);
      if (hit((int)sx, (int)py, (int)SWW, (int)ph) && in.tap_y > top && in.tap_y < H - BAR) {
        sfx(SFX_OPEN);
        views_save_async(); resume_save(); find_vaults_soon(0); screen = S_PICK; return;
      }
    }
    GROUP(0, 0, sink(key_of(38, 1, 1), under && in.down_x >= px && in.down_x < px + pw), px + pw / 2, py + ph / 2, 1);
    glass(px, py, pw, ph, 0);
    // (the accent as an avatar, a heart in it)
    circle(px + 38, py + ph / 2, 24, ACC); gloss(px + 38, py + ph / 2, 24, RGBA(255, 255, 255, 80));
    heart(px + 38, py + ph / 2 + 1, 8, with_alpha(BG, 255)); // (cut out in the background's colour)
    const char *vn = strrchr(cfg.vault, '/'); vn = vn ? vn + 1 : cfg.vault[0] ? cfg.vault : "Your vault";
    const float tw0 = 210; // (the words' room: the ring right after them, nothing wasted)
    text_fit(px + 72, py + 32, TEXT, 18, vn, (int)tw0);
    char l2[80]; snprintf(l2, sizeof l2, "%d items  \u00b7  %d day%s in a row", vault.n, cfg.streak_n, cfg.streak_n == 1 ? "" : "s");
    text_fit(px + 72, py + 54, DIM, 13, l2, (int)tw0);
    if (cfg.streak_n >= 2) icon("flame", px + 72 + fminf(text_w(13, l2), tw0) + 12, py + 50, ACC);
    text(px + 72, py + 76, FAINT, 11, "Tap for your stats and achievements \u203a");
    if (hit((int)px, (int)py, (int)pw, (int)ph) && in.tap_y > top && in.tap_y < H - BAR) { sfx(SFX_OPEN); stats_back = S_SETTINGS; screen = S_STATS; return; }
    // the ring: pictures, videos, comics, the app's own data
    if (store_state == 0) store_measure();
    float rcx = px + 72 + tw0 + 58, rcy = py + ph / 2, ro = 38, ri = 25;
    int64_t parts[4] = {store_kind[0], store_kind[1], store_kind[2], store_data}, tot = 0;
    for (int k = 0; k < 4; k++) tot += parts[k] > 0 ? parts[k] : 0;
    unsigned pc[4] = {with_alpha(acc_goal ? acc_goal : ACC, 255), RGBA(90, 160, 240, 255), RGBA(240, 170, 70, 255), RGBA(176, 164, 174, 255)};
    const char *pn[4] = {"Pictures", "Videos", "Comics", "App data"};
    static unsigned ring_at; // (when it began to fill round: each time Settings opens, once it's measured and painted)
    if (came || store_state != 2) ring_at = 0;
    const float rg = ring_at ? cv_out3(run(ring_at, 44)) : 0;
    if (store_ring(rcx, rcy, ro, ri, parts, store_state == 2 ? tot : 0, rg, pc) && !ring_at && store_state == 2) ring_at = now_at() + (came ? 12 : 0);
    if (store_state != 2) { const float t = turning(70); arc(rcx, rcy, (ro + ri) / 2, ro - ri - 5, t, t + 0.16f, with_alpha(ACC, 150)); } // (being measured: a light going round it)
    char tb[24]; double gb = tot / 1073741824.0;
    const double up = tot * (double)rg; // (the number goes up as the ring fills)
    if (store_state != 2) snprintf(tb, sizeof tb, "…"); else if (gb >= 1) snprintf(tb, sizeof tb, "%.1f", up / 1073741824.0); else snprintf(tb, sizeof tb, "%.0f", up / 1048576.0);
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
  PN("settings: your card");
  // (which options are on, 0 to 1, on its way from one to the other: such a one's icon has its colour, its row is a shade lighter)
  float set_on[ST_N];
  for (int r = 0; r < ST_N; r++) {
    const char *rv = rows[r].value;
    const int on = !strncmp(rv, "On", 2) || (r == ST_ECO && cfg.eco) || (r == ST_SOUNDS && cfg.sounds > 0)
                || (r == ST_DRIVE && rv[0]) || ((r == ST_DECOY || r == ST_TLOCK) && rv[0] && strncmp(rv, "Off", 3))
                || (r == ST_CONV && cfg.conv) || (r == ST_DEBRID && debrid_row_on()) || (r == ST_TMDB && tmdb_row_on()) || (r == ST_DBL && cfg.dbltap) || (r == ST_SAVEQ && cfg.wfull)
                || (r == ST_REAR && (rear_of(0) != 6 || rear_of(1) != 6)) || (r == ST_ORIENT && cfg.iorient);
    const int del = r == ST_DELPICS || r == ST_DELVIDS || r == ST_DELCOMICS || r == ST_DELALL || r == ST_RESET;
    set_on[r] = on_off(key_of(39, 1, r), on && !del);
  }
  // (the rows, then the chosen one's light over them: it glides from one to the next)
  for (int k = 0; k < NORD; k++) {
    const int y = top + (int)ypos[k] - (int)at_y;
    if (ORDER[k] >= 0 && y + rh >= top - 10 && y <= H - BAR) rrect(30, y, RW, 54, 14, mix_col(SURF, TEXT, 0.085f * set_on[ORDER[k]])); // (one that's on: a shade lighter)
  }
  const float sel_y = follow_from(key_of(38, 0, set_follow), set_follow ? top + ypos[at] - set_to : ypos[at], set_follow ? top + ypos[at] - set_to : ypos[at], 0.42f) + (set_follow ? set_scroll - at_y : top - at_y);
  if (sel_y > top - 60 && sel_y < H - BAR) { // (its light: the row's own shape, the accent in it breathing, and a glow of it round it)
    SOFT(sel_y != floorf(sel_y));
    const float br = 0.5f + 0.5f * wave(0.055f, 0);
    glow_box(30, sel_y, RW, 54, 18, 12, with_alpha(ACC, (int)(16 + 74 * br)));
    glass_ex(30, sel_y, RW, 54, 0, 14);
    rrect(31, sel_y + 1, RW - 2, 52, 13, RGBA(12, 6, 12, (int)(112 * (1 - br)))); // (at its lowest it goes well down into the dark)
    rrect(31, sel_y + 1, RW - 2, 52, 13, with_alpha(ACC, (int)(4 + 66 * br)));
  }
  for (int k = 0; k < NORD; k++) {
    const int y = top + (int)ypos[k] - (int)at_y;
    if (y + rh < top - 10 || y > H - BAR) continue;
    if (ORDER[k] < 0) {
      int sct = -ORDER[k] - 1;
      { const float g = 0.5f + 0.5f * wave(0.05f, sct); // (each section's icon, a soft glow of the accent behind it, breathing; nothing changes size)
        float gy = y + hh - 16;
        glow(46, gy, 24, with_alpha(ACC, (int)(24 + 34 * g)));
        icon_run(icon_find(SECT_ICON[sct]), 0, 46, gy, mix_col(ACC, RGBA(255, 244, 238, 255), 0.5f), mix_col(ACC, RGBA(96, 20, 96, 255), 0.22f)); }
      { // (its name, as every section's in the app)
        const int sw = title_w(21, SECT[sct]);
        title(70, y + hh - 8, TEXT, 21, SECT[sct]);
        vita2d_draw_rectangle(70 + sw + 12, y + hh - 15, 30 + RW - (82 + sw), 1, with_alpha(ACC, 60));
      }
      continue;
    }
    const int r = ORDER[k], del = r == ST_DELPICS || r == ST_DELVIDS || r == ST_DELCOMICS || r == ST_DELALL || r == ST_RESET;
    const float lit = on_off(key_of(39, 0, r), r == set_sel);
    GROUP(0, 0, sink(key_of(39, 5, r), in.touching && !in.moved && in.down_y > top && in.down_x <= W - 42 && in.down_y >= y && in.down_y < y + 54), 30 + RW / 2, y + 27, 1);
    int vw = rows[r].value[0] ? text_w(18, rows[r].value) + 24 : 0;
    // (a value just changed: a pill of the accent sweeps open behind it and thins away, what changed of it rolls
    //  over, and the row's icon hops)
    static char prevv[ST_N][24]; static unsigned tog_at[ST_N];
    if (strncmp(prevv[r], rows[r].value, 23)) { if (prevv[r][0] && !came) tog_at[r] = now_at(); snprintf(prevv[r], sizeof prevv[r], "%s", rows[r].value); }
    const float ch = run(tog_at[r], 24), pop = tog_at[r] ? pop_sc_at(tog_at[r]) : 1;
    if (ch >= 1 && pop == 1) tog_at[r] = 0;
    if (del) { // (asked once: red, a line running out under it while the second press counts)
      const int armed = r == set_sel && delete_armed && frame_no - delete_armed_at < 180;
      const float ar = on_off(key_of(39, 4, r), armed);
      if (ar > 0) {
        rrect(30, y, RW, 54, 14, RGBA(255, 60, 70, (int)(60 * ar)));
        if (armed) { SOFT(1); vita2d_draw_rectangle(46, y + 49, (RW - 32) * (1 - run(delete_armed_at, 180)), 2, RGBA(255, 120, 120, (int)(255 * ar))); }
        GROUP(14 * (1 - ar), 0, 1, 0, 0, ar);
        text(30 + RW - 24 - text_w(17, "\u2715 again"), y + 33, RGBA(255, 150, 150, 255), 17, "\u2715 again");
      }
    }
    { // (each row's icon at its left: its own colour when it's on, red on the ones that delete)
      static const char *const ROW_ICON[ST_N] = {
        [ST_SEARCH] = "search", [ST_VOL] = "speaker", [ST_SOUNDS] = "bell", [ST_DBL] = "tap", [ST_GLOW] = "glow",
        [ST_DRIVE] = "cloud", [ST_WIFI] = "wifi", [ST_PIN] = "lock", [ST_DECOY] = "eye_off", [ST_COVER] = "calc",
        [ST_TLOCK] = "tlock", [ST_STATS] = "stats", [ST_CLEAN] = "swipe", [ST_HEALTH] = "pulse", [ST_THEME] = "palette",
        [ST_BGS] = "layers", [ST_SNDPACK] = "note", [ST_CONV] = "convert", [ST_VAULT] = "folder", [ST_CACHE] = "eraser",
        [ST_COMICS] = "book", [ST_VIEW] = "vf_fit", [ST_TEXT] = "textsize", [ST_ACCPIC] = "drop", [ST_DUPES] = "stack",
        [ST_REAR] = "touchpad", [ST_ORIENT] = "rotate", [ST_DECOR] = "star", [ST_OTAGS] = "tag", [ST_STORAGE] = "sdcard",
        [ST_SAVEQ] = "save", [ST_DELPICS] = "image", [ST_DELVIDS] = "film", [ST_DELCOMICS] = "book", [ST_DELALL] = "trash",
        [ST_RESET] = "refresh", [ST_DATEDIV] = "calendar", [ST_VPLAYER] = "clip", [ST_ECO] = "eco", [ST_EVEN] = "film", [ST_LOOPS] = "clip", [ST_SHOWS] = "film", [ST_SUBS] = "textsize", [ST_DEBRID] = "key", [ST_TMDB] = "star", [ST_CLOSED] = "pulse",
      };
      // (each has two tones of its own, light above, deep below, as if lit from over it: on, its solid shape in them on a
      //  small tile of its deep one, its lines deeper still; off, its lines alone, grey with a breath of the light one)
      static const struct { uint8_t top[3], foot[3]; } TONE[ST_N] = {
        [ST_ECO] = {{186, 232, 178}, {52, 150, 116}},     // (a leaf: sage to fir)
        [ST_PIN] = {{255, 230, 172}, {198, 138, 52}},     // (a lock: champagne to old gold)
        [ST_SOUNDS] = {{255, 208, 164}, {218, 112, 66}},  // (a bell: apricot to copper)
        [ST_DRIVE] = {{184, 220, 255}, {78, 124, 214}},   // (a cloud: sky to cornflower)
        [ST_DECOY] = {{216, 196, 255}, {122, 92, 206}},   // (an eye: lilac to amethyst)
        [ST_TLOCK] = {{255, 190, 164}, {206, 84, 72}},    // (peach to terracotta)
        [ST_CONV] = {{168, 236, 224}, {42, 144, 158}},    // (seafoam to teal)
        [ST_DEBRID] = {{190, 240, 204}, {50, 156, 112}},  // (a key: mint to jade)
        [ST_TMDB] = {{168, 230, 246}, {52, 128, 196}},    // (a star: ice to sapphire)
        [ST_ACCPIC] = {{250, 190, 232}, {178, 74, 156}},  // (a drop: orchid to plum)
        [ST_DBL] = {{255, 194, 208}, {214, 76, 116}},     // (a tap: blush to raspberry)
        [ST_SAVEQ] = {{200, 206, 255}, {92, 100, 212}},   // (periwinkle to indigo)
        [ST_REAR] = {{222, 236, 170}, {124, 158, 66}},    // (pistachio to olive)
        [ST_ORIENT] = {{188, 240, 246}, {62, 150, 190}},  // (glacier to lagoon)
        [ST_DECOR] = {{255, 236, 212}, {222, 146, 112}},  // (a star: pearl to rose gold)
        [ST_OTAGS] = {{255, 204, 188}, {212, 100, 84}},   // (a tag: shell to coral)
        [ST_DATEDIV] = {{255, 190, 190}, {190, 70, 92}},  // (a calendar: rose to garnet)
      };
      const uint8_t *tt = TONE[r].top, *tf = TONE[r].foot;
      const unsigned top_c = tt[0] ? RGBA(tt[0], tt[1], tt[2], 255) : mix_col(ACC, RGBA(255, 244, 238, 255), 0.55f), foot_c = tt[0] ? RGBA(tf[0], tf[1], tf[2], 255) : mix_col(ACC, RGBA(96, 20, 96, 255), 0.22f);
      const float on = set_on[r];
      const unsigned ic = del ? RGBA(255, 110, 110, 255) : mix_col4(mix_col(DIM, top_c, 0.3f), mix_col(TEXT, top_c, 0.25f), lit);
      float ix = 60, iy = y + 27;
      const int mark = ROW_ICON[r] ? icon_find(ROW_ICON[r]) : -1;
      if (on > 0) { // (the tile, a hair of light along its rim)
        const float t = 32 * (0.86f + 0.14f * on);
        SOFT(on < 1);
        rrect(ix - t / 2, iy - t / 2, t, t, 10, with_alpha(top_c, (int)(46 * on)));
        rrect(ix - t / 2 + 1, iy - t / 2 + 1, t - 2, t - 2, 9, with_alpha(mix_col(foot_c, RGBA(20, 12, 18, 255), 0.66f), (int)(235 * on)));
      }
      SOFT(r == ST_ECO && cfg.eco);
      if (r == ST_ECO && cfg.eco) { const float sw = wave(0.06f, 0); ix += sw * 1.5f; iy -= fabsf(sw); } // (on, its leaf sways a little, as in a breeze)
      GROUP(0, 0, pop, ix, iy, 1);
      if (mark >= 0 && on > 0) {
        icon_run(mark, 1, ix, iy, with_alpha(top_c, (int)(255 * on)), with_alpha(foot_c, (int)(255 * on)));
        icon_at(mark, 0, ix, iy, ICONS[mark].px, with_alpha(mix_col(foot_c, RGBA(26, 10, 22, 255), 0.62f), (int)(255 * on)));
      }
      if (mark >= 0 && on < 1) icon_at(mark, 0, ix, iy, ICONS[mark].px, with_alpha(ic, (int)((ic >> 24) * (1 - on))));
    }
    text_fit(86, y + 24, TEXT, 18, rows[r].name, RW - 80 - (vw ? 60 : 0));
    text_fit(86, y + 45, mix_col(FAINT, DIM, lit), 14, rows[r].hint, RW - 80 - vw); // (cut short of the value; a little brighter on the light)
    if (rows[r].value[0]) {
      const int vw0 = text_w(18, rows[r].value), vr = 30 + RW - 24; // (its right edge)
      if (ch < 1) { SOFT(1); const float pw = (vw0 + 28) * (0.4f + 0.6f * cv_out3(ch)); rrect_round(vr - vw0 / 2.0f - pw / 2, y + 12, pw, 30, 15, with_alpha(ACC, (int)(120 * (1 - ch)))); }
      int is_on = !strcmp(rows[r].value, "On"), is_off = !strcmp(rows[r].value, "Off");
      if (is_on || is_off) {
        // an on/off: a switch whose knob goes across on a spring, a little past and back, drawn out while it's on its way
        static Spring kp[ST_N]; static int kinit[ST_N];
        if (!kinit[r] || came) { kinit[r] = 1; kp[r] = (Spring){is_on, 0}; }
        spring(&kp[r], is_on, 0.34f, 0.62f, 0.002f);
        const float sw = 50, shh = 28, sx0 = vr - sw, sy0 = y + 13, long_ = fminf(9, fabsf(kp[r].v) * 60);
        const float kpos = fminf(1.08f, fmaxf(-0.08f, kp[r].x)), on_mix = cv_01(kp[r].x), kd = shh - 6;
        SOFT(kp[r].v != 0);
        rrect_round(sx0, sy0, sw, shh, shh / 2, mix_col(SURF2, ACC, on_mix));
        sheen(sx0, sy0, sw, shh, shh / 2, 0, 0.6f, 30);
        const float kx = sx0 + 3 + kpos * (sw - 6 - kd) - long_ / 2;
        rrect_round(kx, sy0 + 4.5f, kd + long_, kd, kd / 2, RGBA(0, 0, 0, 80));
        rrect_round(kx, sy0 + 3, kd + long_, kd, kd / 2, RGBA(250, 246, 248, 255));
        knob_tick(kx + (kd + long_) / 2, sy0 + 3 + kd / 2, kd / 2, (kp[r].x - 0.5f) * 2, mix_col(ACC, RGBA(20, 12, 16, 255), 0.25f)); // (on: a tick writes itself into it)
      } else {
        const unsigned vc = changed[r] ? mix_col(TEXT, ACC, 0.45f) : DIM;
        roll_text(key_of(39, 2, r), vr, y + 34, vc, 18, rows[r].value, 1);
        if (changed[r]) text(vr - vw0 + 1, y + 34, with_alpha(vc, (int)(110 * cv_part(ch, 0.7f, 1))), 18, rows[r].value); // (a touch bolder: once it has rolled over)
      }
    }
    if (hit(30, y, RW, 54) && in.tap_y > top && in.tap_y < H - BAR && in.down_x <= W - 42) { if (set_sel != r) delete_armed = 0; set_sel = r; in.pressed |= SCE_CTRL_CROSS; }
  }
  grp_back_to(&list);
  PN("settings: rows");
  if (set_follow) focus_ring_box(30, top + ypos[at] - set_to, RW, 54, 14); // (scrolled freely: it's for finding your place with the buttons)
  vita2d_draw_rectangle(0, 0, W, top - 4, BG);
  { // (the title as a logo, filling its row beside the girl: a soft drop in the accent's shade, the
    //  word, a heart for the i's dot, a stroke under it and the count beneath)
    const int ty = 66;
    page_title(30, ty, "Settings", 4, 1, 255); // (picker.c: the Wi-Fi and Drive pages' titles too)
    textf(31, ty + 36, FAINT, 14, "%d items%s", vault.n, vault.untraceable ? "  ·  Untraceable" : "");
  }
  // (the girl with the peace sign, all of her in the title row at the right, her animation playing)
  PN("settings: title");
  clip_to(0, 0, W, top - 4);
  decor_draw(DEC_PEACE, W - 104, top - 4, PEACE_H, 255);
  clip_off();
  PN("settings: the girl");
  // (a scroll bar beside the rows, the sections' starts marked on it. A finger on it drags it, a light
  //  pull onto each section's mark as it passes, the section's name in a bubble beside it; let go, it
  //  settles on the nearest section)
  static int sb_drag, sb_last_sec = -1;
  if (total > room) {
    const float bt = top + 20, bh2 = H - 28 - bt; // (as long as it can be: the title row to the screen's foot, beside the tab bar; fixed whether that's tucked or not)
    const float span = total - room;
    if (in.touching && !sb_drag && in.down_x > W - 42 && in.down_y > top && frame_no - in.down_frame < 2 * beats) { sb_drag = 1; sb_last_sec = -1; }
    if (!in.touching) sb_drag = 0;
    if (sb_drag) { // (to where the finger is: no pull onto the sections, no settling after)
      glide(&set_scroll, cv_01((in.ty - bt - 15) / (bh2 - 30)) * span, 0.55f, 0.5f);
      set_v = 0; set_follow = 0;
    }
    int sec_k = -1; // (the section the bar is in)
    for (int k = 0; k < NORD; k++) if (ORDER[k] < 0 && fminf(ypos[k], span) <= set_scroll + 1) sec_k = k;
    if (sb_drag && sec_k != sb_last_sec) { if (sb_last_sec >= 0) sfx(SFX_TICK); sb_last_sec = sec_k; }
    tube_bar(W - 33, bt, bh2, set_scroll / span, sb_drag, sb_drag && sec_k >= 0 ? SECT[-ORDER[sec_k] - 1] : NULL);
  }
  // touch scrolls, whatever row it's over, and a flick keeps going; the D-pad and the left stick go from row to row
  const int on_list = in.down_y > top && in.down_x <= W - 42;
  if (in.touching && on_list && !sb_drag) { if (in.moved) set_follow = 0; if (!set_follow) scroll_drag(&set_scroll, -in.drag_dy, hi); set_v = 0; }
  if (in.flicked && on_list) { set_v = -in.fvy * 1.4f; set_follow = 0; }
  if (!in.touching && !set_follow) scroll_run(&set_scroll, &set_v, hi);
  { static float last_ss; chrome_follow(set_scroll - last_ss, set_scroll); last_ss = set_scroll; } // (the tab bar tucks as it scrolls down)
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) {
    sfx(SFX_TICK); delete_armed = 0; // (asked for one thing, a press on another isn't its yes)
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
    chrome_lead(k == 0 || (k == 1 && ORDER[0] < 0) ? -1 : step, hi);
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
      case ST_DRIVE: if (cross) { open_drive(S_SETTINGS); return; } break;
      case ST_PIN:
        if (cross && !ime_open) { ime_number = 1; ime_start(12, "A new PIN (4 to 6 digits)", "", 1); }
        else if (!cross && pin.on) { pin.on_wake = !pin.on_wake; sfx_toggle(pin.on_wake); pin_save(); }
        break;
      case ST_DECOY:
        if (!pin.on) { sfx_nope(); say("Turn the PIN lock on first"); break; }
        if (cross && !ime_open) { ime_number = 1; ime_start(13, "The decoy PIN (not the real one)", "", 1); }
        else if (!cross) {
          // which vault it opens: the others on the card, in turn
          find_vaults_soon(0); // (one copied over since: there at the next press)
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
      case ST_STATS: if (cross) { sfx(SFX_OPEN); stats_back = S_SETTINGS; screen = S_STATS; return; } break;
      case ST_CLOSED: if (cross) { if (closed_any()) closed_open(); else sfx_nope(); return; } break;
      case ST_DEBRID: if (cross || d) { debrid_open(); return; } break;
      case ST_TMDB: if (cross || d) { tmdb_open(); return; } break;
      case ST_WIFI: if (cross) { sfx(SFX_OPEN); wf_return = S_SETTINGS; wf_last[0] = 0; wf_debrid = 0; screen = S_WIFI; return; } break;
      case ST_VAULT: if (cross) { views_save_async(); resume_save(); find_vaults_soon(0); screen = S_PICK; return; } break;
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
      case ST_ORIENT: if (cross || d) { cfg.iorient = cfg.vorient = (cfg.iorient + (d < 0 ? 2 : 1)) % 3; sfx(SFX_TOGGLE); cfg_save(); } break;
      case ST_DATEDIV: if (cross || d) { cfg.datediv = !cfg.datediv; sfx_toggle(cfg.datediv); cfg_save(); } break;
      case ST_VPLAYER: if (cross || d) { extern int lv_video_sys_only; cfg.vsys = !cfg.vsys; lv_video_sys_only = cfg.vsys; lv_video_retry(); sfx_toggle(cfg.vsys); cfg_save(); say(cfg.vsys ? "MP4s: the system player (from the next video)" : "MP4s: smooth, through the H.264 hardware (from the next video)"); } break;
      case ST_SHOWS: if (cross || d) { cfg.noshows = !cfg.noshows; sfx_toggle(!cfg.noshows); shows_changed(); cfg_save(); } break;
      case ST_SUBS: if (cross || d) subs_flip(); break;
      case ST_LOOPS: if (cross || d) { cfg.oneprev = !cfg.oneprev; sfx_toggle(!cfg.oneprev); cfg_save(); } break;
      case ST_EVEN: if (cross || d) { cfg.motion = !cfg.motion; lv_video_even = !cfg.motion; sfx_toggle(!cfg.motion); cfg_save(); } break;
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
          const int n = vault_drop(drop);
          free(drop);
          if (n < 0) break;
          char m[80]; snprintf(m, sizeof m, "%d deleted", n);
          say(m); sfx(SFX_DELETE);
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
          cache_clearing = 1;
          if (aside(cache_clear_main, NULL, 64)) { say("Clearing the thumbnail cache\u2026"); }
          else { cache_clear_main(NULL); }
        }
        break;
      case ST_COVER: cfg.hide = !cfg.hide; sfx_toggle(cfg.hide); break;
      case ST_TLOCK: cfg.tlock = (cfg.tlock + d + 4) & 3; sfx(SFX_TOGGLE); break;
      case ST_CLEAN: if (cross) { sfx(SFX_OPEN); clean_open(); return; } break;
      case ST_HEALTH: if (cross) { sfx(SFX_OPEN); health_again(); screen = S_HEALTH; return; } break;
    }
    cfg_save();
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_TAB); screen = S_LIBRARY; }
  draw_bar();
}
