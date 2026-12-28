// The Browser's first start: a small window over the blurred Browser, asking the default source of each
// kind (Pictures, Clips, Episodes, Comics) and the default order, one step each, its choices as pills. The Episodes' and
// the Comics' can be left to the app: a button measures them and puts the best first. Before the Episodes: Debrid's key.
// (part of main.c's one translation unit: #included there after web.c, vbrowse.c and manga_ui.c)
enum { BS_PIC, BS_CLIP, BS_DEBRID, BS_EP, BS_COMIC, BS_SORT, BS_N };
static int bs_step, bs_sel[BS_N] = {-1, -1, -1, -1, -1, -1};
static int bs_up = -1, bs_mine, bs_asked; // (the arrows are on what's over the choices, or in their place: which of them, -1 none; mine: a bit each step chosen by hand; asked: whose best order was asked for here)
static unsigned bs_open_at, bs_step_at, bs_close_at;
static int bs_dir;
static float bs_scroll;
static vita2d_texture *bs_was; // (the step before, going as the next one comes: a picture of it)
// (the choices of a step: what each pill shows; returns how many)
typedef struct { int k; const char *name, *ic; int slot, off; } BsOpt;
static int bs_opts(int step, BsOpt *o, int cap) {
  int n = 0;
  if (step == BS_PIC) {
    int vis[LV_MAX_SITES], nv = sites_visible(vis);
    for (int i = 0; i < nv && n < cap; i++) o[n++] = (BsOpt){vis[i], LV_SITES[vis[i]].name, LV_SITES[vis[i]].icon, SITE_SLOT(vis[i]), 0};
  } else if (step == BS_CLIP || step == BS_EP) {
    for (int k = 0; k < nvsources() && n < cap; k++)
      if (vsource_short(k) == (step == BS_CLIP) && (vsource_listed(k) || (vsource_site(k) == debrid_site() && debrid_usable()))) o[n++] = (BsOpt){k, vsource_name(k), vsource_icon(k), 32 + k, 0};
  } else if (step == BS_COMIC) {
    for (int k = 0; k < nmsources() && n < cap; k++) o[n++] = (BsOpt){k, msource_name(k), msource_icon(k), 64 + k, 0};
  } else if (step == BS_SORT) {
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
  bs_open_at = bs_step_at = now_at();
  bs_step = 0; bs_dir = 0; bs_scroll = 0; bs_up = -1; bs_mine = bs_asked = 0;
  BsOpt o[64]; int n;
  bs_sel[BS_PIC] = cfg.site;
  n = bs_opts(BS_CLIP, o, 64); { int p = vb_pref_of(1); bs_sel[BS_CLIP] = p >= 0 ? p : n ? o[0].k : -1; }
  n = bs_opts(BS_EP, o, 64); { int p = ep_main_src(); bs_sel[BS_EP] = p >= 0 ? p : n ? o[0].k : -1; }
  { int m = cm_main_src(); bs_sel[BS_COMIC] = m >= 0 ? m : mg.src; }
  bs_sel[BS_SORT] = cfg.wsort;
}
// The best order asked for here has come, on whichever step the window is by now: its main one's the chosen one
static void bs_best(void) {
  for (int c = 0; c < 2; c++) {
    const int step = c ? BS_COMIC : BS_EP;
    if (!(bs_asked >> step & 1) || best.said[c] <= 0 || best.want >> c & 1) continue;
    bs_asked &= ~(1 << step); bs_mine &= ~(1 << step);
    const int p = c ? cm_main_src() : ep_main_src();
    if (p >= 0) bs_sel[step] = p;
  }
}
static void bs_finish(void) {
  bs_best();
  int site = bs_sel[BS_PIC];
  snprintf(cfg.bclip, sizeof cfg.bclip, "%s", bs_sel[BS_CLIP] >= 0 ? vsource_name(bs_sel[BS_CLIP]) : "");
  snprintf(cfg.bep, sizeof cfg.bep, "%s", bs_sel[BS_EP] >= 0 ? vsource_name(bs_sel[BS_EP]) : "");
  snprintf(cfg.bcomic, sizeof cfg.bcomic, "%s", bs_sel[BS_COMIC] >= 0 ? msource_name(bs_sel[BS_COMIC]) : "");
  int sort = bs_sel[BS_SORT] >= 0 ? bs_sel[BS_SORT] : 0;
  if (sort == LV_SORT_HOT && !LV_SITES[site].hot) sort = LV_SORT_LATEST;
  int again = site != cfg.site || sort != cfg.wsort;
  cfg.site = site; cfg.wsort = sort;
  cfg.bsetup = 1;
  for (int c = 0; c < 2; c++) if (bs_mine >> (c ? BS_COMIC : BS_EP) & 1) es_by_hand(c); // (chosen by hand: no order of the app's own puts another there)
  if (bs_sel[BS_EP] >= 0) ep_main_from(bs_sel[BS_EP]);
  if (bs_sel[BS_COMIC] >= 0) cm_main_from(bs_sel[BS_COMIC]);
  vb_last_clip = -1;
  bs_apply();
  cfg_save();
  if (again) web_search();
  sfx(SFX_DONE);
  say("Browser set up");
}
enum { BS_H = 440 };
static void bs_go(int step) {
  if (step < 0 || step >= BS_N || step == bs_step) return;
  bs_was = grab_rows((H - BS_H) / 2, (H + BS_H) / 2);
  bs_up = -1;
  bs_dir = step > bs_step ? 1 : -1; bs_step = step; bs_step_at = now_at(); bs_scroll = 0;
  sfx(SFX_TAB);
}
static void bs_chosen(void) { // (one of the pills: that's the main one, whatever's best)
  if (bs_step != BS_EP && bs_step != BS_COMIC) return;
  bs_mine |= 1 << bs_step; bs_asked &= ~(1 << bs_step);
  best.want &= ~(1 << (bs_step == BS_COMIC)); best.said[bs_step == BS_COMIC] = 0;
}
static void draw_browser_setup(void) {
  if (bs_close_at) { bs_close_at = 0; bs_open_at = 0; bs_finish(); return; } // (its picture goes away over the Browser: turns.c)
  { // (back from another screen, where a key was sent from a phone: once the Browser's there again, so it's that behind the window)
    static unsigned seen, back_at, back_no;
    if (bs_open_at && drawn_no - seen > 3) { back_at = now_at(); back_no = drawn_no; }
    seen = drawn_no;
    if (!bs_open_at) back_at = 0;
    if (back_at && (run(back_at, 26) < 1 || drawn_no - back_no < 10)) { // (some pictures of it, too: the display's a few behind)
      live(); return;
    }
  }
  bs_start();
  bs_best();
  enum { ww = 640, wh = BS_H, wx = (W - ww) / 2, wy = (H - wh) / 2, A = 255 };
  WINDOW(122, GO_DOWN, wx, wy, ww, wh);
  popup_backdrop(110, win_up);
  rrect(wx, wy + 6, ww, wh, 28, RGBA(0, 0, 0, 90 * A / 255));
  rrect(wx, wy, ww, wh, 28, with_alpha(SURF, A));
  // the steps: one pill, the glass lens sliding to the step shown, a check on the ones passed
  static const char *names[BS_N] = {"Pictures", "Clips", "Debrid", "Episodes", "Comics", "Order"};
  static const char *icons[BS_N] = {"kind_image_l", "kind_clip_l", "key", "kind_camera_l", "kind_book_l", "sort"};
  const int segh = 64, segw = ww - 40, segx = wx + 20, segy = wy + 18, tw5 = segw / BS_N;
  {
    static Slide lens;
    SOFT(slide_to(&lens, segx + 4 + bs_step * tw5, tw5 - 8));
    rrect_round(segx - 1, segy - 1, segw + 2, segh + 2, (segh + 2) / 2.0f, RGBA(0, 0, 0, 110 * A / 255));
    rrect_round(segx, segy, segw, segh, segh / 2.0f, with_alpha(mix_col(SURF2, BG, 0.25f), A));
    glass(lens.l.x, segy + 4, lens.r.x - lens.l.x, segh - 8, 1);
  }
  for (int s = 0; s < BS_N; s++) {
    int cx = segx + s * tw5 + tw5 / 2, on = s == bs_step;
    const float lit = on_off(key_of(46, s, 1), on), dn = on_off(key_of(46, s, 2), s < bs_step);
    icon_pop(icons[s], cx, segy + 26, 1 + 0.1f * lit, mix_col(s < bs_step ? TEXT : DIM, ACC, lit));
    text_center(cx, segy + 55, mix_col(DIM, TEXT, lit), 12, names[s]);
    if (dn > 0) { const float p = cv_back(dn); SOFT(dn < 1); circle(cx + 20, segy + 16, 8 * p, ACC); icon_sc("check", cx + 20, segy + 16, 0.45f * p, RGBA(20, 12, 16, 255)); }
    if (hit(segx + s * tw5, segy, tw5, segh)) { bs_go(s); in.tap = 0; }
  }
  // the question
  static const char *ask[BS_N] = {"Default picture site", "Default clips source", "Do you use Debrid?", "Main episodes source", "Main comics source", "Default order"};
  static const char *sub[BS_N] = {"Opens when the Browser starts.", "Opens from the Clips tab.", "Optional: episodes from torrents, by your own account. Off without its API key.", "Looked on first for an episode; the others are its backups.", "Looked on first for a comic; the others are its backups.", "How picture results are sorted."};
  // (from step to step, the way it's gone: the one before goes out as this one comes in)
  const float su = run(bs_step_at, 20), se = cv_out3(su);
  const int ty = segy + segh + 40;
  old_part(&bs_was, su, -bs_dir * 80, wx + 8, segy + segh + 8, ww - 16, wh - 78 - segh - (segy - wy));
  {
    GROUP((1 - se) * 70 * bs_dir, 0, 1, 0, 0, se);
    title(wx + 28, ty, TEXT, 24, ask[bs_step]);
    text(wx + 28, ty + 24, DIM, 14, sub[bs_step]);
  }
  // over the choices, of the Episodes and the Comics: the best of them, by what each has and how fast it is
  const int two = bs_step == BS_EP || bs_step == BS_COMIC, comics = bs_step == BS_COMIC, key_step = bs_step == BS_DEBRID;
  int bestof = 0;
  if (two) {
    char l[160]; float far;
    const int r = best_told(comics, l, sizeof l, &far), cx = wx + 24, cy = ty + 40, cw = ww - 48, ch = 58;
    const float d = cv_out3(run(bs_step_at, 16)), part = follow(key_of(46, 60 + comics, 6), far), set = on_off(key_of(46, 60 + comics, 7), r == 2);
    GROUP((1 - d) * 70 * (bs_dir < 0 ? -1 : 1), 0, sink(key_of(46, 60 + comics, 5), touch_on(cx, cy, cw, ch)), cx + cw / 2, cy + ch / 2, d);
    rrect_round(cx, cy, cw, ch, 18, with_alpha(ACC, bs_up == 0 ? 120 : 76));
    sheen(cx, cy, cw, ch, 18, 0, 0.5f, 26);
    circle(cx + 32, cy + ch / 2, 19, with_alpha(ACC, 200));
    if (r == 1) { arc(cx + 32, cy + ch / 2, 22, 3, 0, 1, with_alpha(TEXT, 60)); arc(cx + 32, cy + ch / 2, 22, 3, 0, part, TEXT); spinner(cx + 32, cy + ch / 2, 8); }
    else { if (set < 1) icon_sc("sparkle", cx + 32, cy + ch / 2, 0.9f * (1 - set), TEXT); if (set > 0) icon_sc("check", cx + 32, cy + ch / 2, 0.8f * cv_back(set), TEXT); }
    bold(cx + 64, cy + 26, TEXT, 17, r == 1 ? "Finding the best order\u2026" : r == 2 ? "The best order is set" : "\u25b3 Choose the best for me", cw - 80);
    text_fit(cx + 64, cy + 45, with_alpha(TEXT, 200), 13, r ? l : comics ? "Measures them: the one with the most comics and a quick answer leads" : "Measures them: the one with the most episodes and a good speed leads", cw - 80);
    if (bs_up == 0 && !touch_mode) focus_ring_round(cx, cy, cw, ch, 18);
    if (hit(cx, cy, cw, ch)) { bestof = 1; in.tap = 0; }
  }
  if (key_step) debrid_setup(wx + 24, ty + 40, ww - 48, bs_step_at, bs_dir, &bs_up);
  // the choices: pills in rows, the chosen one glass with the accent's ring
  BsOpt o[64];
  int n = bs_opts(bs_step, o, 64);
  int sel = bs_find(o, n, bs_sel[bs_step]);
  const int ph = 46, pgap = 10, px0 = wx + 24, pxmax = wx + ww - 24, py0 = ty + (two ? 110 : 44), ph_area = wy + wh - 76 - py0;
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
    glide(&bs_scroll, want, 0.3f, 0.3f); }
  clip_to(wx + 4, py0 - 4, wx + ww - 4, py0 + ph_area + 4);
  const float at_y = floorf(bs_scroll + 0.5f);
  for (int i = 0; i < n; i++) {
    const float x = pxs[i], y = py0 + pys[i] - at_y;
    if (y + ph < py0 - 4 || y > py0 + ph_area + 4) continue;
    const int on = i == sel;
    const float d = cv_out3(run(bs_step_at + (unsigned)(i * 1.2f), 16)); // (each pill comes in a moment after the last)
    const int a = A;
    const int down = in.touching && !in.moved && in.down_x >= x && in.down_x < x + pws[i] && in.down_y >= y && in.down_y < y + ph;
    GROUP((1 - d) * (24 + 46 * (bs_dir != 0)) * (bs_dir < 0 ? -1 : 1), at_y - bs_scroll, sink(key_of(46, 40 + i, 3), down), x + pws[i] / 2.0f, y + ph / 2.0f, d);
    if (on) { glass(x, y, pws[i], ph, 1); rrect_round(x - 2, y - 2, pws[i] + 4, ph + 4, (ph + 4) / 2.0f, with_alpha(ACC, 70 * a / 255)); glass(x, y, pws[i], ph, 1); }
    else rrect_round(x, y, pws[i], ph, ph / 2.0f, with_alpha(SURF2, 220 * a / 255));
    unsigned tc = o[i].off ? FAINT : on ? TEXT : DIM;
    int tx = (int)x + 18;
    if (o[i].slot >= 0) {
      draw_logo(o[i].slot, o[i].ic, o[i].name, x + 12, y + 9, 28, a);
      tx = (int)x + 48;
    } else if (o[i].ic) { icon_sc(o[i].ic, x + 26, y + ph / 2.0f, 0.8f, on ? ACC : tc); tx = (int)x + 46; }
    text(tx, (int)y + ph / 2 + 6, with_alpha(tc, a), 15, o[i].name);
    if (hit((int)x, (int)y, pws[i], ph) && in.tap_y >= py0 && in.tap_y < py0 + ph_area) {
      if (o[i].off) { sfx_nope(); say("This site has no Hot order"); }
      else { bs_sel[bs_step] = o[i].k; sel = i; bs_chosen(); sfx(SFX_SELECT); }
      in.tap = 0;
    }
  }
  clip_off();
  if (!n && !key_step) text(px0, py0 + 26, DIM, 15, "No source of this kind is reachable now.");
  if (rows * (ph + pgap) - pgap > ph_area) { // (more below or above: a faint fade at that edge)
    if (bs_scroll > 2) grad(wx + 4, py0 - 4, ww - 8, 18, SURF, 200, 0, 0);
    if (bs_scroll < rows * (ph + pgap) - pgap - ph_area - 2) grad(wx + 4, py0 + ph_area - 14, ww - 8, 18, SURF, 0, 200, 0);
  }
  // the foot: Back, the step dots, Next (Done on the last)
  int fy = wy + wh - 62, bh = 46;
  int last = bs_step == BS_N - 1;
  const char *nl = last ? "Done" : key_step && !debrid_usable() ? "Skip" : "Next";
  int nw = text_w(16, nl) + 70, nx = wx + ww - 24 - nw;
  rrect_round(nx, fy + 3, nw, bh, bh / 2.0f, with_alpha(mix_col(ACC, RGBA(0, 0, 0, 255), 0.45f), A));
  int ndown = in.touching && in.down_x >= nx && in.down_x < nx + nw && in.down_y >= fy && in.down_y < fy + bh;
  {
    GROUP(0, follow_from(key_of(46, 1, 5), 0, ndown ? 3 : 0, 0.5f), 1, 0, 0, 1);
    rrect_round(nx, fy, nw, bh, bh / 2.0f, with_alpha(ACC, A));
    sheen(nx, fy, nw, bh, bh / 2.0f, 0, 0.6f, 75 * A / 255);
    text(nx + 18, fy + bh / 2 + 7, RGBA(255, 255, 255, A), 16, "✕");
    text(nx + 49, fy + bh / 2 + 7, RGBA(255, 255, 255, A), 16, nl);
  }
  int bw = text_w(15, "Back") + 64, bx = wx + 24;
  const float bin = on_off(key_of(46, 2, 5), bs_step > 0); // (Back: from the second step on)
  if (bin > 0) {
    GROUP(-20 * (1 - bin), 0, 1, 0, 0, bin);
    rrect_round(bx, fy, bw, bh, bh / 2.0f, with_alpha(SURF2, A));
    text(bx + 16, fy + bh / 2 + 6, DIM, 15, "○");
    text(bx + 45, fy + bh / 2 + 6, TEXT, 15, "Back");
  }
  { // (the steps as dots, the light going from one to the next)
    static Slide dot;
    const float x0 = wx + ww / 2 - (BS_N - 1) * 9;
    for (int s = 0; s < BS_N; s++) circle(x0 + s * 18, fy + bh / 2, 3.5f, with_alpha(TEXT, s < bs_step ? 140 : 60));
    SOFT(slide_to(&dot, x0 + bs_step * 18 - 5, 10));
    rrect_round(dot.l.x, fy + bh / 2 - 5, dot.r.x - dot.l.x, 10, 5, ACC);
  }
  win_done(28);
  // input
  int cols_sel = sel;
  in.pressed |= stick_dirs();
  if (two) {
    if (bs_up == 0) {
      if (in.pressed & SCE_CTRL_CROSS) { bestof = 1; in.pressed &= ~(unsigned)SCE_CTRL_CROSS; }
      if (in.pressed & SCE_CTRL_DOWN) { bs_up = -1; sfx(SFX_TICK); } else if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) sfx_bump();
      in.pressed &= ~(unsigned)(SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
    } else if ((in.pressed & SCE_CTRL_UP) && (!n || !pys[sel])) { bs_up = 0; sfx(SFX_TICK); in.pressed &= ~(unsigned)SCE_CTRL_UP; }
    if (bestof || (in.pressed & SCE_CTRL_TRIANGLE)) { best_ask(comics); bs_asked |= 1 << bs_step; }
  }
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
  if (n && cols_sel != sel) { bs_sel[bs_step] = o[cols_sel].k; bs_chosen(); }
  if (in.pressed & SCE_CTRL_LTRIGGER) bs_go(bs_step - 1);
  if (in.pressed & SCE_CTRL_RTRIGGER) bs_go(bs_step + 1);
  int next = (in.pressed & SCE_CTRL_CROSS) || hit(nx, fy, nw, bh);
  int back = (bs_step > 0 && ((in.pressed & SCE_CTRL_CIRCLE) || hit(bx, fy, bw, bh)));
  if (next) { if (last) { bs_close_at = now_at(); } else bs_go(bs_step + 1); }
  else if (back) bs_go(bs_step - 1);
  in.pressed = 0; in.tap = 0;
}
