// The Browser's first start: a small window over a blue backdrop, asking the default source of each
// kind (Pictures, Clips, Episodes, Comics) and the default order, one step each, its choices as pills.
// (part of main.c's one translation unit: #included there after web.c, vbrowse.c and manga_ui.c)
enum { BS_PIC, BS_CLIP, BS_EP, BS_COMIC, BS_SORT, BS_N };
static int bs_step, bs_sel[BS_N] = {-1, -1, -1, -1, -1};
static unsigned bs_open_at, bs_step_at, bs_close_at;
static int bs_dir;
static float bs_scroll;
// (the choices of a step: what each pill shows; returns how many)
typedef struct { int k; const char *name, *ic; int slot, off; } BsOpt;
static int bs_opts(int step, BsOpt *o, int cap) {
  int n = 0;
  if (step == BS_PIC) {
    int vis[LV_MAX_SITES], nv = sites_visible(vis);
    for (int i = 0; i < nv && n < cap; i++) o[n++] = (BsOpt){vis[i], LV_SITES[vis[i]].name, LV_SITES[vis[i]].icon, vis[i], 0};
  } else if (step == BS_CLIP || step == BS_EP) {
    for (int k = 0; k < nvsources() && n < cap; k++)
      if (vsource_short(k) == (step == BS_CLIP) && !vsource_blocked(k)) o[n++] = (BsOpt){k, vsource_name(k), vsource_icon(k), 32 + k, 0};
  } else if (step == BS_COMIC) {
    for (int k = 0; k < nmsources() && n < cap; k++) o[n++] = (BsOpt){k, msource_name(k), msource_icon(k), 64 + k, 0};
  } else {
    static const char *ic[LV_NSORTS] = {"newest", "flame", "crown", "shuffle"};
    int site = bs_sel[BS_PIC] >= 0 ? bs_sel[BS_PIC] : cfg.site;
    for (int k = 0; k < LV_NSORTS && n < cap; k++) o[n++] = (BsOpt){k, LV_SORT_NAMES[k], ic[k], -1, k == LV_SORT_HOT && !LV_SITES[site].hot};
  }
  return n;
}
static int bs_find(const BsOpt *o, int n, int k) { for (int i = 0; i < n; i++) if (o[i].k == k) return i; return 0; }
// (a saved source's index by its name, -1 if it's gone)
static int bs_vsrc_named(const char *nm, int want_short) {
  if (!nm[0]) return -1;
  for (int k = 0; k < nvsources(); k++) if (vsource_short(k) == want_short && !vsource_blocked(k) && !strcmp(vsource_name(k), nm)) return k;
  return -1;
}
static int bs_msrc_named(const char *nm) {
  for (int k = 0; nm[0] && k < nmsources(); k++) if (!strcmp(msource_name(k), nm)) return k;
  return -1;
}
// (the defaults chosen: the comics' source set before the Comics tab first opens it)
static void bs_apply(void) {
  int m = bs_msrc_named(cfg.bcomic);
  if (m >= 0 && !mg.books) mg.src = m;
}
static int vb_pref_of(int want_short) { return bs_vsrc_named(want_short ? cfg.bclip : cfg.bep, want_short); }
static int bs_active(void) {
  static int applied;
  if (!applied) { applied = 1; bs_apply(); }
  return !cfg.bsetup && screen == S_WEB && !wq_hidden && sheet == SH_NONE;
}
static void bs_start(void) {
  if (bs_open_at) return;
  bs_open_at = bs_step_at = frame_no ? frame_no : 1;
  bs_step = 0; bs_dir = 0; bs_scroll = 0;
  BsOpt o[64]; int n;
  bs_sel[BS_PIC] = cfg.site;
  n = bs_opts(BS_CLIP, o, 64); { int p = vb_pref_of(1); bs_sel[BS_CLIP] = p >= 0 ? p : n ? o[0].k : -1; }
  n = bs_opts(BS_EP, o, 64); { int p = vb_pref_of(0); bs_sel[BS_EP] = p >= 0 ? p : n ? o[0].k : -1; }
  { int m = bs_msrc_named(cfg.bcomic); bs_sel[BS_COMIC] = m >= 0 ? m : mg.src; }
  bs_sel[BS_SORT] = cfg.wsort;
}
static void bs_finish(void) {
  int site = bs_sel[BS_PIC];
  snprintf(cfg.bclip, sizeof cfg.bclip, "%s", bs_sel[BS_CLIP] >= 0 ? vsource_name(bs_sel[BS_CLIP]) : "");
  snprintf(cfg.bep, sizeof cfg.bep, "%s", bs_sel[BS_EP] >= 0 ? vsource_name(bs_sel[BS_EP]) : "");
  snprintf(cfg.bcomic, sizeof cfg.bcomic, "%s", bs_sel[BS_COMIC] >= 0 ? msource_name(bs_sel[BS_COMIC]) : "");
  int sort = bs_sel[BS_SORT] >= 0 ? bs_sel[BS_SORT] : 0;
  if (sort == LV_SORT_HOT && !LV_SITES[site].hot) sort = LV_SORT_LATEST;
  int again = site != cfg.site || sort != cfg.wsort;
  cfg.site = site; cfg.wsort = sort;
  cfg.bsetup = 1;
  vb_last_clip = -1;
  bs_apply();
  cfg_save();
  if (again) web_search();
  sfx(SFX_DONE);
  say("Browser set up");
}
static void bs_go(int step) {
  if (step < 0 || step >= BS_N || step == bs_step) return;
  bs_dir = step > bs_step ? 1 : -1; bs_step = step; bs_step_at = frame_no; bs_scroll = 0;
  sfx(SFX_TAB);
}
// (the blue behind the window: a deep gradient, slow lighter blobs drifting, fading in)
static void bs_backdrop(float a) {
  popup_backdrop(60, a);
  for (int y = 0; y < H; y += 8) {
    float v = (float)y / H;
    vita2d_draw_rectangle(0, y, W, 8, RGBA((int)(14 + 10 * v), (int)(34 + 30 * v), (int)(96 + 60 * v), (int)(205 * a)));
  }
  float t = frame_no * 0.012f;
  for (int b = 0; b < 5; b++) { // (soft lights: a few rings each, fainter outwards)
    float bx = W * (0.1f + 0.2f * b) + sinf(t * (0.6f + b * 0.13f) + b * 1.9f) * 80;
    float by = H * (b % 2 ? 0.78f : 0.22f) + cosf(t * (0.5f + b * 0.09f) + b) * 50;
    float r = 150 + 30 * sinf(t * 0.7f + b);
    for (int k = 0; k < 5; k++) circle(bx, by, r * (1 - k * 0.17f), RGBA(80, 150, 255, (int)(9 * a)));
  }
}
static void draw_browser_setup(void) {
  bs_start();
  float close_e = 0;
  if (bs_close_at) {
    float cu = fminf(1, (frame_no - bs_close_at) / 12.0f);
    close_e = cu * cu * (3 - 2 * cu);
    in.pressed = 0; in.tap = 0; in.touching = 0;
    if (cu >= 1) { bs_close_at = 0; bs_open_at = 0; bs_finish(); return; }
  }
  float ou = fminf(1, (frame_no - bs_open_at) / 18.0f), spring = 1 - expf(-5 * ou) * cosf(6 * ou);
  float fade = fminf(1, ou * 2) * (1 - close_e);
  bs_backdrop(fade);
  const int ww = 640, wh = 404;
  int wx = (W - ww) / 2, wy = (H - wh) / 2 - (int)((1 - spring) * 70) + (int)(close_e * 60);
  int A = (int)(255 * fade);
  rrect(wx, wy + 6, ww, wh, 28, RGBA(0, 0, 0, 90 * A / 255));
  rrect(wx, wy, ww, wh, 28, with_alpha(SURF, A));
  // the steps: one pill, the glass lens sliding to the step shown, a check on the ones passed
  static const char *names[BS_N] = {"Pictures", "Clips", "Episodes", "Comics", "Order"};
  static const char *icons[BS_N] = {"kind_image_l", "kind_clip_l", "kind_camera_l", "kind_book_l", "sort"};
  const int segh = 64, segw = ww - 40, segx = wx + 20, segy = wy + 18, tw5 = segw / BS_N;
  {
    static float lens = -1;
    float want = segx + 4 + bs_step * tw5;
    if (lens < 0) lens = want;
    lens += (want - lens) * ease(0.3f);
    if (fabsf(want - lens) < 0.3f) lens = want;
    rrect_round(segx - 1, segy - 1, segw + 2, segh + 2, (segh + 2) / 2.0f, RGBA(0, 0, 0, 110 * A / 255));
    rrect_round(segx, segy, segw, segh, segh / 2.0f, with_alpha(mix_col(SURF2, BG, 0.25f), A));
    glass(lens, segy + 4, tw5 - 8, segh - 8, 1);
  }
  for (int s = 0; s < BS_N; s++) {
    int cx = segx + s * tw5 + tw5 / 2, on = s == bs_step;
    icon(icons[s], cx, segy + 26, on ? ACC : s < bs_step ? TEXT : DIM);
    text_center(cx, segy + 55, on ? TEXT : DIM, 12, names[s]);
    if (s < bs_step) { circle(cx + 20, segy + 16, 8, ACC); icon_sc("check", cx + 20, segy + 16, 0.45f, RGBA(20, 12, 16, 255)); }
    if (hit(segx + s * tw5, segy, tw5, segh)) { bs_go(s); in.tap = 0; }
  }
  // the question
  static const char *ask[BS_N] = {"Default picture site", "Default clips source", "Default episodes source", "Default comics source", "Default order"};
  static const char *sub[BS_N] = {"Opens when the Browser starts.", "Opens from the Clips tab.", "Opens from the Episodes tab.", "Opens from the Comics tab.", "How picture results are sorted."};
  float su = fminf(1, (frame_no - bs_step_at) / 14.0f), se = 1 - (1 - su) * (1 - su) * (1 - su);
  int slide = (int)((1 - se) * 70 * bs_dir);
  int ty = segy + segh + 40;
  text(wx + 28 + slide, ty, with_alpha(TEXT, (int)(A * se)), 22, ask[bs_step]);
  text(wx + 28 + slide, ty + 24, with_alpha(DIM, (int)(A * se)), 14, sub[bs_step]);
  // the choices: pills in rows, the chosen one glass with the accent's ring
  BsOpt o[64];
  int n = bs_opts(bs_step, o, 64);
  int sel = bs_find(o, n, bs_sel[bs_step]);
  const int ph = 46, pgap = 10, px0 = wx + 24, pxmax = wx + ww - 24, py0 = ty + 44, ph_area = wy + wh - 76 - py0;
  int pxs[64], pys[64], pws[64], rows = 1;
  { int x = px0, y = 0;
    for (int i = 0; i < n; i++) {
      int w = text_w(15, o[i].name) + 64;
      if (x + w > pxmax && x > px0) { x = px0; y += ph + pgap; rows++; }
      pxs[i] = x; pys[i] = y; pws[i] = w; x += w + pgap;
    } }
  // (the chosen row kept in view)
  { float want = bs_scroll;
    if (n && pys[sel] - want > ph_area - ph) want = pys[sel] - (ph_area - ph);
    if (n && pys[sel] < want) want = pys[sel];
    bs_scroll += (want - bs_scroll) * ease(0.35f); }
  vita2d_set_clip_rectangle(wx + 4, py0 - 4, wx + ww - 4, py0 + ph_area + 4);
  vita2d_enable_clipping();
  for (int i = 0; i < n; i++) {
    float x = pxs[i] + slide, y = py0 + pys[i] - bs_scroll;
    if (y + ph < py0 - 4 || y > py0 + ph_area + 4) continue;
    int on = i == sel;
    float d = fminf(1, fmaxf(0, (frame_no - bs_step_at - i * 1.2f) / 10.0f)); // (each pill comes in a moment after the last)
    int a = (int)(A * d);
    if (on) { glass(x, y, pws[i], ph, 1); rrect_round(x - 2, y - 2, pws[i] + 4, ph + 4, (ph + 4) / 2.0f, with_alpha(ACC, 70 * a / 255)); glass(x, y, pws[i], ph, 1); }
    else rrect_round(x, y, pws[i], ph, ph / 2.0f, with_alpha(SURF2, 220 * a / 255));
    unsigned tc = o[i].off ? FAINT : on ? TEXT : DIM;
    int tx = (int)x + 18;
    if (o[i].slot >= 0) {
      vita2d_texture *t = site_icon_named(o[i].slot, o[i].ic);
      if (t) vita2d_draw_texture_tint_scale(t, x + 12, y + 9, 28 / 112.0f, 28 / 112.0f, RGBA(255, 255, 255, a));
      else draw_letter_icon((int)x + 12, (int)y + 9, 28, o[i].name);
      tx = (int)x + 48;
    } else if (o[i].ic) { icon_sc(o[i].ic, x + 26, y + ph / 2.0f, 0.8f, on ? ACC : tc); tx = (int)x + 46; }
    text(tx, (int)y + ph / 2 + 6, with_alpha(tc, a), 15, o[i].name);
    if (hit((int)x, (int)y, pws[i], ph) && in.tap_y >= py0 && in.tap_y < py0 + ph_area) {
      if (o[i].off) { sfx_nope(); say("This site has no Hot order"); }
      else { bs_sel[bs_step] = o[i].k; sel = i; sfx(SFX_SELECT); }
      in.tap = 0;
    }
  }
  vita2d_disable_clipping();
  if (!n) text(px0, py0 + 26, DIM, 15, "No source of this kind is reachable now.");
  if (rows * (ph + pgap) - pgap > ph_area) { // (more below or above: a faint fade at that edge)
    if (bs_scroll > 2) for (int k = 0; k < 6; k++) vita2d_draw_rectangle(wx + 4, py0 - 4 + k * 3, ww - 8, 3, with_alpha(SURF, 200 - k * 33));
    if (bs_scroll < rows * (ph + pgap) - pgap - ph_area - 2) for (int k = 0; k < 6; k++) vita2d_draw_rectangle(wx + 4, py0 + ph_area + 1 - k * 3, ww - 8, 3, with_alpha(SURF, 200 - k * 33));
  }
  // the foot: Back, the step dots, Next (Done on the last)
  int fy = wy + wh - 62, bh = 46;
  int last = bs_step == BS_N - 1;
  const char *nl = last ? "Done" : "Next";
  int nw = text_w(16, nl) + 70, nx = wx + ww - 24 - nw;
  rrect_round(nx, fy + 3, nw, bh, bh / 2.0f, with_alpha(mix_col(ACC, RGBA(0, 0, 0, 255), 0.45f), A));
  int ndown = in.touching && in.down_x >= nx && in.down_x < nx + nw && in.down_y >= fy && in.down_y < fy + bh;
  rrect_round(nx, fy + (ndown ? 2 : 0), nw, bh, bh / 2.0f, with_alpha(ACC, A));
  rrect_round(nx + 8, fy + 2 + (ndown ? 2 : 0), nw - 16, bh * 0.4f, bh * 0.2f, RGBA(255, 255, 255, 40 * A / 255));
  text(nx + 22, fy + bh / 2 + 7 + (ndown ? 2 : 0), RGBA(255, 255, 255, A), 16, "✕");
  text(nx + 46, fy + bh / 2 + 7 + (ndown ? 2 : 0), RGBA(255, 255, 255, A), 16, nl);
  int bw = text_w(15, "Back") + 64, bx = wx + 24;
  if (bs_step > 0) {
    rrect_round(bx, fy, bw, bh, bh / 2.0f, with_alpha(SURF2, A));
    text(bx + 20, fy + bh / 2 + 6, DIM, 15, "○");
    text(bx + 42, fy + bh / 2 + 6, TEXT, 15, "Back");
  }
  for (int s = 0; s < BS_N; s++) circle(wx + ww / 2 - (BS_N - 1) * 9 + s * 18, fy + bh / 2, s == bs_step ? 5 : 3.5f, s == bs_step ? ACC : with_alpha(TEXT, s < bs_step ? 140 : 60));
  // input
  if (bs_close_at) { in.pressed = 0; in.tap = 0; return; }
  int cols_sel = sel;
  if (n && (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT))) {
    int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : -1, i = sel;
    do i = (i + d + n) % n; while (o[i].off && i != sel);
    cols_sel = i; sfx(SFX_TICK);
  }
  if (n && (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP))) { // (the pill nearest above or below)
    int d = (in.pressed & SCE_CTRL_DOWN) ? 1 : -1, best = -1; float bd = 1e9f;
    float cx = pxs[sel] + pws[sel] / 2.0f;
    for (int i = 0; i < n; i++) {
      if (o[i].off || (d > 0 ? pys[i] <= pys[sel] : pys[i] >= pys[sel])) continue;
      float dd = fabsf((float)(pys[i] - pys[sel])) * 4 + fabsf(pxs[i] + pws[i] / 2.0f - cx);
      if (dd < bd) { bd = dd; best = i; }
    }
    if (best >= 0) { cols_sel = best; sfx(SFX_TICK); } else sfx_nope();
  }
  if (n && cols_sel != sel) bs_sel[bs_step] = o[cols_sel].k;
  if (in.pressed & SCE_CTRL_LTRIGGER) bs_go(bs_step - 1);
  if (in.pressed & SCE_CTRL_RTRIGGER) bs_go(bs_step + 1);
  int next = (in.pressed & SCE_CTRL_CROSS) || hit(nx, fy, nw, bh);
  int back = (bs_step > 0 && ((in.pressed & SCE_CTRL_CIRCLE) || hit(bx, fy, bw, bh)));
  if (next) { if (last) { bs_close_at = frame_no ? frame_no : 1; } else bs_go(bs_step + 1); }
  else if (back) bs_go(bs_step - 1);
  in.pressed = 0; in.tap = 0;
}
