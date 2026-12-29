// The Browser's first start: a small window over the blurred Browser, a step for each kind (Pictures, Clips, Episodes,
// Comics) and one for the rest. Each step asks one thing, and what most won't need is folded away: the sites after the
// first two rows (More), an episodes' or comics' source chosen by hand (the app puts the best first with a button), and, as the
// last step's two rows, Debrid's key and the order the pictures come in.
// (part of main.c's one translation unit: #included there after web.c, vbrowse.c and manga_ui.c)
enum { BS_PIC, BS_CLIP, BS_EP, BS_COMIC, BS_MORE, BS_N, BS_SORT = BS_N }; // (the order: chosen on the last)
static int bs_step, bs_sel[BS_N + 1] = {-1, -1, -1, -1, -1, -1};
static int bs_up = -1, bs_unf[BS_N], bs_mine; // (up: the arrows are on one of the rows or buttons, not on the choices, nor is ✕ Next then: which, -1 none; unf: what's unfolded, a step each, 0 nothing, 1 or 2 which row; mine: a bit each step chosen by hand)
static unsigned bs_open_at, bs_step_at, bs_close_at;
static int bs_dir;
static unsigned bs_unf_at;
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
      if (vsource_short(k) == (step == BS_CLIP) && (vsource_listed(k) || (vsource_site(k) == debrid_site() && debrid_usable()))) o[n++] = (BsOpt){k, vsource_name(k), vsource_icon(k), VS_SLOT(k), 0};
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
  bs_step = 0; bs_dir = 0; bs_scroll = 0; bs_up = -1; bs_mine = 0; memset(bs_unf, 0, sizeof bs_unf);
  BsOpt o[64]; int n;
  bs_sel[BS_PIC] = cfg.site;
  n = bs_opts(BS_CLIP, o, 64); { int p = vb_pref_of(1); bs_sel[BS_CLIP] = p >= 0 ? p : n ? o[0].k : -1; }
  n = bs_opts(BS_EP, o, 64); { int p = ep_main_src(); bs_sel[BS_EP] = p >= 0 ? p : n ? o[0].k : -1; }
  { int m = cm_main_src(); bs_sel[BS_COMIC] = m >= 0 ? m : mg.src; }
  bs_sel[BS_SORT] = cfg.wsort;
}
// (not chosen by hand: whichever is the main one by now, the best order having come, maybe on another step)
static void bs_best(void) {
  CatPage *const keep = cp;
  for (int c = 0; c < 2; c++) {
    const int step = c ? BS_COMIC : BS_EP;
    if (bs_mine >> step & 1) continue;
    const int p = c ? cm_main_src() : ep_main_src();
    if (p >= 0) bs_sel[step] = p;
  }
  cp = keep;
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
enum { BS_H = 464, BS_FOLD = 56 };
static void bs_unfold(int which) { bs_unf[bs_step] = which; bs_unf_at = now_at(); bs_scroll = 0; sfx(which ? SFX_MORE : SFX_CLOSE); }
static void bs_go(int step) {
  if (step < 0 || step >= BS_N || step == bs_step) return;
  bs_was = grab_rows((H - BS_H) / 2, (H + BS_H) / 2);
  bs_up = (step == BS_EP || step == BS_COMIC) && !bs_unf[step] && !(bs_mine >> step & 1) && !(best.want >> (step == BS_COMIC) & 1) && best.said[step == BS_COMIC] <= 0 ? 0 : -1; // (there ✕ is the app's own choice first, then Next)
  bs_dir = step > bs_step ? 1 : -1; bs_step = step; bs_step_at = now_at(); bs_scroll = 0;
  sfx(SFX_TAB);
}
static void bs_chosen(void) { // (one of the pills: that's the main one, whatever's best)
  if (bs_step != BS_EP && bs_step != BS_COMIC) return;
  bs_mine |= 1 << bs_step;
  best.want &= ~(1 << (bs_step == BS_COMIC)); best.said[bs_step == BS_COMIC] = 0;
}
// A row that unfolds: what it's for, how it is now (or a label, no), and the arrow, turned down once it's open. 1: tapped
static int bs_fold(int id, float x, float y, float w, const char *ic, const char *name, const char *sub, const char *val, const char *no, unsigned noc, int open, int lit) {
  const float u = follow_from(key_of(46, 70 + id, 1), open, open, 0.2f);
  GROUP(0, 0, sink(key_of(46, 70 + id, 2), touch_on((int)x, (int)y, (int)w, BS_FOLD)), x + w / 2, y + BS_FOLD / 2, 1);
  rrect_round(x, y, w, BS_FOLD, 18, with_alpha(mix_col(SURF2, TEXT, 0.04f + 0.05f * u), 235));
  icon_sc(ic, x + 30, y + BS_FOLD / 2, 0.8f, mix_col(DIM, ACC, u));
  icon_turned(icon_find("chev_r"), x + w - 26, y + BS_FOLD / 2, 1.5707963f * (1 - 2 * u), DIM);
  float vx = x + w - 46;
  if (no) { vx -= key_label_w(no); key_label(vx, y + BS_FOLD / 2 - 12, no, noc); }
  else if (val[0]) { int vw = text_w(15, val); if (vw > w / 2 - 60) vw = (int)w / 2 - 60; vx -= vw; text_fit(vx, y + BS_FOLD / 2 + 6, noc ? noc : DIM, 15, val, vw + 2); }
  const int room = (int)(vx - x) - 74;
  bold(x + 58, y + (sub[0] ? 25 : BS_FOLD / 2 + 6), TEXT, 16, name, room);
  if (sub[0]) text_fit(x + 58, y + 43, DIM, 13, sub, room);
  if (lit && !touch_mode) focus_ring_round(x, y, w, BS_FOLD, 18);
  return hit((int)x, (int)y, (int)w, BS_FOLD);
}
// Yes or No, side by side, the light on the one it is
static void yes_no(int id, float x, float y, float w, float h, int on) {
  static Slide lens;
  const float half = w / 2, u = follow_from(key_of(46, 90 + id, 1), on, on, 0.24f);
  rrect_round(x, y, w, h, h / 2, with_alpha(mix_col(SURF2, BG, 0.35f), 240));
  SOFT(slide_to(&lens, x + 3 + (on ? half - 3 : 0), half));
  rrect_round(lens.l.x, y + 3, lens.r.x - lens.l.x, h - 6, h / 2 - 3, mix_col(mix_col(SURF2, TEXT, 0.22f), ACC, cv_01(u)));
  sheen(lens.l.x, y + 3, lens.r.x - lens.l.x, h - 6, h / 2 - 3, 0, 0.5f, 26);
  text_center(x + half / 2 + 1, y + h / 2 + 6, mix_col(TEXT, DIM, u), 15, "No");
  text_center(x + half * 1.5f - 1, y + h / 2 + 6, mix_col(DIM, TEXT, u), 15, "Yes");
}
static void draw_browser_setup(void) {
  if (bs_close_at) { bs_close_at = 0; bs_open_at = 0; bs_finish(); return; } // (its picture goes away over the Browser: turns.c)
  { // (the Browser's just come, for the first time or back from where a key was sent from a phone: once it's there and still, so
    // it's that behind the window, blurred, not the page before. An emulator that doesn't sync its surfaces shows no blur, or an old one)
    static unsigned seen, here_at, here_no;
    if (drawn_no - seen > 3) { here_at = now_at(); here_no = drawn_no; }
    seen = drawn_no;
    if (here_at && (run(here_at, 32) < 1 || drawn_no - here_no < 12)) { live(); in.pressed = 0; in.tap = 0; return; }
    here_at = 0;
  }
  if (debrid_shown()) { draw_debrid(); return; } // (all there is to set about it: its window, in place of this one)
  bs_start();
  bs_best();
  enum { ww = 640, wh = BS_H, wx = (W - ww) / 2, wy = (H - wh) / 2, A = 255 };
  WINDOW(122, GO_DOWN, wx, wy, ww, wh);
  popup_backdrop(110, win_up);
  rrect(wx, wy + 6, ww, wh, 28, RGBA(0, 0, 0, 90 * A / 255));
  rrect(wx, wy, ww, wh, 28, with_alpha(SURF, A));
  // the steps: one pill, the glass lens sliding to the step shown, a check on the ones passed
  static const char *names[BS_N] = {"Pictures", "Clips", "Episodes", "Comics", "Extras"};
  static const char *icons[BS_N] = {"kind_image_l", "kind_clip_l", "kind_camera_l", "kind_book_l", "sliders"};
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
  static const char *ask[BS_N] = {"Pick a picture site", "Pick a clips source", "Where to watch episodes", "Where to read comics", "Anything else?"};
  static const char *sub[BS_N] = {"The one the Browser opens with. The others stay a tap away.", "The one the Clips tab opens with.", "What one source hasn't got is looked for on the others.", "What one source hasn't got is looked for on the others.", "Nothing here is needed, and all of it can be changed later."};
  // (from step to step, the way it's gone: the one before goes out as this one comes in)
  const float su = run(bs_step_at, 20), se = cv_out3(su);
  const int ty = segy + segh + 40;
  old_part(&bs_was, su, -bs_dir * 80, wx + 8, segy + segh + 8, ww - 16, wh - 78 - segh - (segy - wy));
  {
    GROUP((1 - se) * 70 * bs_dir, 0, 1, 0, 0, se);
    title(wx + 28, ty, TEXT, 24, ask[bs_step]);
    text(wx + 28, ty + 24, DIM, 14, sub[bs_step]);
  }
  // the rows: of the Episodes and the Comics the app's own choice, a card, and under it one that unfolds to choose by hand; on
  // the last step Debrid's and the order's. The one unfolded moves up to the top, the other's gone meanwhile
  const int two = bs_step == BS_EP || bs_step == BS_COMIC, comics = bs_step == BS_COMIC, more = bs_step == BS_MORE;
  const int px0 = wx + 24, pw = ww - 48, pxmax = px0 + pw, r0 = ty + 44, open = bs_unf[bs_step];
  int act = -1; // (what's pressed: 0 and 1 the rows, 2 and 3 Debrid's buttons, 4 the app's choice by its button)
  const float in1 = cv_out3(run(bs_step_at, 16)), in2 = cv_out3(run(bs_step_at + 2, 16)), from = (bs_dir < 0 ? -70 : 70) * (bs_dir != 0);
  const float u1 = two || more ? follow_from(key_of(46, 80 + bs_step, 1), open == 1, open == 1, 0.2f) : 0, u2 = more ? follow_from(key_of(46, 80 + bs_step, 2), open == 2, open == 2, 0.2f) : 0;
  if (two) {
    char l[160]; float far;
    const int r = best_told(comics, l, sizeof l, &far), cx = px0, cw = pw, ch = 76;
    const float part = follow(key_of(46, 60 + comics, 6), far), set = on_off(key_of(46, 60 + comics, 7), r == 2);
    if (u1 < 1) {
      GROUP((1 - in1) * from, -20 * u1, sink(key_of(46, 60 + comics, 5), !open && touch_on(cx, r0, cw, ch)), cx + cw / 2, r0 + ch / 2, in1 * (1 - u1));
      rrect_round(cx, r0, cw, ch, 22, with_alpha(ACC, 76 + 44 * (bs_up == 0)));
      sheen(cx, r0, cw, ch, 22, 0, 0.5f, 26);
      circle(cx + 42, r0 + ch / 2, 23, with_alpha(ACC, 200));
      if (r == 1) { arc(cx + 42, r0 + ch / 2, 27, 3, 0, 1, with_alpha(TEXT, 60)); arc(cx + 42, r0 + ch / 2, 27, 3, 0, part, TEXT); spinner(cx + 42, r0 + ch / 2, 9); }
      else { if (set < 1) icon_sc("sparkle", cx + 42, r0 + ch / 2, 1.1f * (1 - set), TEXT); if (set > 0) icon_sc("check", cx + 42, r0 + ch / 2, 0.95f * cv_back(set), TEXT); }
      bold(cx + 82, r0 + 34, TEXT, 19, r == 1 ? "Finding the best one\u2026" : r == 2 ? "The best one is chosen" : "\u25b3 Choose the best for me", cw - 98);
      text_fit(cx + 82, r0 + 56, with_alpha(TEXT, 200), 14, r ? l : "Suggested: tries them all and puts the best one first", cw - 98);
      if (bs_up == 0 && !open && !touch_mode) focus_ring_round(cx, r0, cw, ch, 22);
      if (!open && hit(cx, r0, cw, ch)) { act = 4; in.tap = 0; }
    }
    const int s = bs_sel[bs_step];
    GROUP((1 - in2) * from, 0, 1, 0, 0, in2);
    if (bs_fold(comics, px0, r0 + (ch + 14) * (1 - u1), pw, "sliders", "Choose it myself", "", s < 0 ? "" : comics ? msource_name(s) : vsource_name(s), NULL, 0, open, bs_up == 1)) { act = 1; in.tap = 0; }
    if (!comics && u1 < 1) { // (the Episodes' alone: JAV too?)
      const float in3 = cv_out3(run(bs_step_at + 4, 16)), jy = r0 + ch + 14 + BS_FOLD + 12 + 20 * u1;
      GROUP((1 - in3) * from, 0, 1, 0, 0, in3 * (1 - u1));
      rrect_round(px0, jy, pw, BS_FOLD, 18, with_alpha(mix_col(SURF2, TEXT, 0.04f), 235));
      icon_sc("kind_camera_l", px0 + 30, jy + BS_FOLD / 2, 0.8f, mix_col(DIM, ACC, on_off(key_of(46, 60, 8), cfg.jav)));
      bold(px0 + 58, jy + 25, TEXT, 16, "JAV films too?", pw - 230);
      text_fit(px0 + 58, jy + 43, DIM, 13, "Real Japanese films with adults. Change it any time", pw - 220);
      yes_no(0, pxmax - 146, jy + (BS_FOLD - 38) / 2, 132, 38, cfg.jav);
      if (bs_up == 5 && !open && !touch_mode) focus_ring_round(px0, jy, pw, BS_FOLD, 18);
      if (!open && hit(px0, (int)jy, pw, BS_FOLD)) { jav_set(in.tap_x < pxmax - 150 ? !cfg.jav : in.tap_x >= pxmax - 80); sfx_toggle(cfg.jav); in.tap = 0; }
    }
  }
  if (more) {
    unsigned c = 0;
    const char *no = debrid_label(&c);
    if (u2 < 1) {
      GROUP((1 - in1) * from, -20 * u2, 1, 0, 0, in1 * (1 - u2));
      if (bs_fold(2, px0, r0, pw, "key", "Debrid", "More episodes, with your own account", no ? "" : "On", no, no ? c : DK_GREEN, open == 1, bs_up == 0) && open != 2) { act = 0; in.tap = 0; }
    }
    if (u1 > 0) {
      GROUP(0, -14 * (1 - u1), 1, 0, 0, u1);
      const int b = debrid_setup(px0, r0 + BS_FOLD + 10, pw, bs_up - 2);
      if (b >= 0 && open == 1) { act = 2 + b; in.tap = 0; }
    }
    if (u1 < 1) {
      GROUP((1 - in2) * from, 20 * u1, 1, 0, 0, in2 * (1 - u1));
      if (bs_fold(3, px0, r0 + (BS_FOLD + 12) * (1 - u2), pw, "sort", "Order of pictures", "What a search shows first", LV_SORT_NAMES[bs_sel[BS_SORT] >= 0 ? bs_sel[BS_SORT] : 0], NULL, 0, open == 2, bs_up == 1) && open != 1) { act = 1; in.tap = 0; }
    }
  }
  // the choices: pills in rows, the chosen one glass with the accent's ring. Folded, two rows of them and More
  const int kind = !two && !more ? bs_step : two ? open ? bs_step : -1 : open == 2 ? BS_SORT : -1;
  BsOpt o[64];
  int n = kind >= 0 ? bs_opts(kind, o, 64) : 0;
  int sel = n ? bs_find(o, n, bs_sel[kind]) : 0;
  const int ph = 46, pgap = 10, py0 = kind == bs_step && !two ? r0 : r0 + BS_FOLD + 12, ph_area = wy + wh - 76 - py0, mw = text_w(15, "More") + 56;
  int pxs[64], pys[64], pws[64], rows = 1, left = 0, mx = 0, my = 0;
  for (int pass = 0; pass < 2; pass++) {
    int x = px0, y = 0, fits = 0;
    rows = 1;
    for (int i = 0; i < n; i++) {
      int w = text_w(15, o[i].name) + 64;
      if (x + w > pxmax && x > px0) { x = px0; y += ph + pgap; rows++; }
      pxs[i] = x; pys[i] = y; pws[i] = w; x += w + pgap;
      if (y <= ph + pgap && (y == 0 || x + mw <= pxmax)) { fits = i + 1; mx = x + mw <= pxmax ? x : px0; my = x + mw <= pxmax ? y : y + ph + pgap; }
    }
    if (two || more || open || rows <= 2) break;
    if (sel >= fits && !pass) { const BsOpt s = o[sel]; memmove(o + 1, o, (size_t)sel * sizeof *o); o[0] = s; sel = 0; continue; } // (the chosen one's always in sight)
    left = n - fits; n = fits; rows = 2;
    break;
  }
  // (the chosen row kept in view)
  { float want = bs_scroll;
    if (n && pys[sel] - want > ph_area - ph) want = pys[sel] - (ph_area - ph);
    if (n && pys[sel] < want) want = pys[sel];
    if (rows * (ph + pgap) - pgap <= ph_area) want = 0;
    glide(&bs_scroll, want, 0.3f, 0.3f); }
  clip_to(wx + 4, py0 - 4, wx + ww - 4, py0 + ph_area + 4);
  const float at_y = floorf(bs_scroll + 0.5f);
  const unsigned since = bs_unf_at > bs_step_at ? bs_unf_at : bs_step_at;
  for (int i = 0; i < n; i++) {
    const float x = pxs[i], y = py0 + pys[i] - at_y;
    if (y + ph < py0 - 4 || y > py0 + ph_area + 4) continue;
    const int on = i == sel;
    const float d = cv_out3(run(since + (unsigned)(i * 1.2f), 16)); // (each pill comes in a moment after the last)
    const int down = in.touching && !in.moved && in.down_x >= x && in.down_x < x + pws[i] && in.down_y >= y && in.down_y < y + ph;
    GROUP((1 - d) * (24 + 46 * (bs_dir != 0 && since == bs_step_at)) * (bs_dir < 0 ? -1 : 1), at_y - bs_scroll, sink(key_of(46, 40 + i, 3), down), x + pws[i] / 2.0f, y + ph / 2.0f, d);
    if (on) { glass(x, y, pws[i], ph, 1); rrect_round(x - 2, y - 2, pws[i] + 4, ph + 4, (ph + 4) / 2.0f, with_alpha(ACC, 70)); glass(x, y, pws[i], ph, 1); }
    else rrect_round(x, y, pws[i], ph, ph / 2.0f, with_alpha(SURF2, 220));
    unsigned tc = o[i].off ? FAINT : on ? TEXT : DIM;
    int tx = (int)x + 18;
    if (o[i].slot >= 0) {
      draw_logo(o[i].slot, o[i].ic, o[i].name, x + 12, y + 9, 28, 255);
      tx = (int)x + 48;
    } else if (o[i].ic) { icon_sc(o[i].ic, x + 26, y + ph / 2.0f, 0.8f, on ? ACC : tc); tx = (int)x + 46; }
    text(tx, (int)y + ph / 2 + 6, tc, 15, o[i].name);
    if (hit((int)x, (int)y, pws[i], ph) && in.tap_y >= py0 && in.tap_y < py0 + ph_area) {
      if (o[i].off) { sfx_nope(); say("This site has no Hot order"); }
      else { bs_sel[kind] = o[i].k; sel = i; bs_chosen(); sfx(SFX_SELECT); }
      in.tap = 0;
    }
  }
  if (left) { // (the rest: unfolded by a tap, or by going on past the last one)
    const float d = cv_out3(run(since + (unsigned)(n * 1.2f), 16)), y = py0 + my;
    GROUP((1 - d) * (24 + 46 * (bs_dir != 0)) * (bs_dir < 0 ? -1 : 1), 0, sink(key_of(46, 39, 3), touch_on(mx, (int)y, mw, ph)), mx + mw / 2, y + ph / 2, d);
    ring_r(mx, y, mw, ph, ph / 2.0f, 0, with_alpha(TEXT, 60));
    text(mx + 18, (int)y + ph / 2 + 6, TEXT, 15, "More");
    icon_turned(icon_find("chev_r"), mx + mw - 22, y + ph / 2, 1.5707963f, DIM);
    if (hit(mx, (int)y, mw, ph)) { bs_unfold(1); in.tap = 0; }
  }
  clip_off();
  if (!n && kind >= 0) text(px0, py0 + 26, DIM, 15, "No source of this kind is reachable now.");
  if (rows * (ph + pgap) - pgap > ph_area) { // (more below or above: a faint fade at that edge)
    if (bs_scroll > 2) grad(wx + 4, py0 - 4, ww - 8, 18, SURF, 200, 0, 0);
    if (bs_scroll < rows * (ph + pgap) - pgap - ph_area - 2) grad(wx + 4, py0 + ph_area - 14, ww - 8, 18, SURF, 0, 200, 0);
  }
  // the foot: Back, the step dots, Next (Done on the last)
  int fy = wy + wh - 62, bh = 46;
  int last = bs_step == BS_N - 1;
  const char *nl = last ? "Done" : "Next";
  int nw = text_w(16, nl) + 70, nx = wx + ww - 24 - nw;
  rrect_round(nx, fy + 3, nw, bh, bh / 2.0f, with_alpha(mix_col(ACC, RGBA(0, 0, 0, 255), 0.45f), A));
  int ndown = in.touching && in.down_x >= nx && in.down_x < nx + nw && in.down_y >= fy && in.down_y < fy + bh;
  {
    const float its = on_off(key_of(46, 1, 6), bs_up < 0 || touch_mode); // (✕ is its own unless the arrows are on something else)
    GROUP(0, follow_from(key_of(46, 1, 5), 0, ndown ? 3 : 0, 0.5f), 1, 0, 0, 1);
    rrect_round(nx, fy, nw, bh, bh / 2.0f, with_alpha(ACC, A));
    sheen(nx, fy, nw, bh, bh / 2.0f, 0, 0.6f, 75 * A / 255);
    if (its > 0) { GROUP(0, 0, 1, 0, 0, its); text(nx + 18, fy + bh / 2 + 7, RGBA(255, 255, 255, A), 16, "✕"); }
    text_center(nx + nw / 2.0f + 14 * its, fy + bh / 2 + 7, RGBA(255, 255, 255, A), 16, nl);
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
  // input: the arrows go between the rows, the choices and Next; ✕ is whatever they're on
  in.pressed |= stick_dirs();
  const unsigned dirs = SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT, way = in.pressed & dirs;
  if (two || more) {
    const int jav = two && !comics && !open, foot = jav ? 5 : more && open == 1 ? 2 : 1; // (the lowest of them)
    if (bs_up >= 0) {
      int to = bs_up;
      if (bs_up == 5) { to = way & SCE_CTRL_UP ? 1 : way & SCE_CTRL_DOWN ? -1 : 5; if (way & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int yes = (way & SCE_CTRL_RIGHT) != 0; if (yes != cfg.jav) { jav_set(yes); sfx_toggle(yes); } in.pressed &= ~dirs; } }
      else if (jav && bs_up == 1 && (way & SCE_CTRL_DOWN)) to = 5;
      else if (bs_up >= 2) to = way & SCE_CTRL_UP ? 0 : way & SCE_CTRL_DOWN ? -1 : way & SCE_CTRL_RIGHT ? 3 : way & SCE_CTRL_LEFT ? 2 : bs_up;
      else if (way & SCE_CTRL_DOWN) to = bs_up == 1 || (two && open) ? -1 : more && open == 1 ? 2 : 1;
      else if ((way & SCE_CTRL_UP) && bs_up == 1 && !open) to = 0;
      if (to != bs_up) { bs_up = to; sfx(SFX_TICK); } else if (way & in.pressed) sfx_bump();
      in.pressed &= ~dirs;
      if (bs_up == 5) { if (in.pressed & SCE_CTRL_CROSS) { jav_set(!cfg.jav); sfx_toggle(cfg.jav); in.pressed &= ~(unsigned)SCE_CTRL_CROSS; } }
      else if (in.pressed & SCE_CTRL_CROSS) { act = two && !bs_up ? 4 : bs_up; in.pressed &= ~(unsigned)SCE_CTRL_CROSS; }
    } else if ((way & SCE_CTRL_UP) && (!n || !pys[sel])) { bs_up = foot; sfx(SFX_TICK); in.pressed &= ~dirs; }
    else if (!n && way) { sfx_bump(); in.pressed &= ~dirs; }
    if (two && (in.pressed & SCE_CTRL_TRIANGLE)) act = 4;
    if (open && (in.pressed & SCE_CTRL_CIRCLE)) { act = open == 2 || two ? 1 : 0; in.pressed &= ~(unsigned)SCE_CTRL_CIRCLE; } // (○: folded again first)
  }
  if (act == 4) { if (bs_mine >> bs_step & 1) bs_mine &= ~(1 << bs_step); if (open) bs_unfold(0); best_ask(comics); bs_up = -1; } // (✕ again is Next, the measuring going on)
  else if (act == 2 || act == 3) { // (back with a key, ✕ is Done)
    bs_up = -1; in.pressed = 0; in.tap = 0;
    if (act == 2) debrid_open(); else debrid_phone();
    return;
  } else if (act >= 0) {
    const int which = more ? act + 1 : 1;
    bs_unfold(open == which ? 0 : which);
    bs_up = bs_unf[bs_step] ? more && which == 1 ? 2 : -1 : act;
  }
  if (act >= 0) { in.pressed = 0; in.tap = 0; return; }
  if (!two && !more && open && (in.pressed & SCE_CTRL_CIRCLE)) { bs_unfold(0); in.pressed &= ~(unsigned)SCE_CTRL_CIRCLE; } // (the sites: two rows of them again)
  int cols_sel = sel;
  if (left && ((in.pressed & SCE_CTRL_RIGHT) ? sel == n - 1 : (in.pressed & SCE_CTRL_DOWN) && pys[sel] == pys[n - 1])) { bs_unfold(1); in.pressed &= ~dirs; } // (past the last one: the rest of them)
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
  if (n && cols_sel != sel) { bs_sel[kind] = o[cols_sel].k; bs_chosen(); }
  if (in.pressed & SCE_CTRL_LTRIGGER) bs_go(bs_step - 1);
  if (in.pressed & SCE_CTRL_RTRIGGER) bs_go(bs_step + 1);
  int next = (in.pressed & SCE_CTRL_CROSS) || hit(nx, fy, nw, bh);
  int back = (bs_step > 0 && ((in.pressed & SCE_CTRL_CIRCLE) || hit(bx, fy, bw, bh)));
  if (next) { if (last) { bs_close_at = now_at(); } else bs_go(bs_step + 1); }
  else if (back) bs_go(bs_step - 1);
  in.pressed = 0; in.tap = 0;
}
