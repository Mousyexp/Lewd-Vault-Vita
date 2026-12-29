// (room above the grid's first row: the chosen card lifts 3, grows 3, and its ring's glow reaches 6 past
//  that; 14 keeps all of it below the top bar)
#define LIB_PAD 14
static int held_card(int i, float *w, float *h); static void held_draw(float page); // (held.c)
static void lc_ahead(int item);      // (reader.c: the page a comic opens at, made ahead)
// The Library: the hero row, the Favorited and Saved rows, the grid.
// (part of main.c's one translation unit: #included there, in order; see main.c)

// ----- the hero row over All: Continue watching -----
// Up to ten of what's shown: episodes stopped part way, the one watched last first. It
// sits above the grid as part of the page (the grid's cards move down by its height), so it scrolls
// away with it. ↑ from the first row goes into it; ←→ along; ✕ opens; ↓ back to the grid.
#define HEAD_H 33 // (a section's heading, section_head in widgets.c: from the section's top to its cards)
// ---- "Favorited": the favourites kept as links (favs.c), a row at the top of Everything, Videos and
//      Comics, the vault's own under "Saved" below it. No row when there are none of that kind ----
#define FROW_BIG (cfg.lmode == 3) // (the Comics mode: the saved comics larger, a little under the shelf's own books)
#define FROW_H (FROW_CH + HEAD_H + 9)
#define SAVED_H 34 // ("Saved" over the vault's own in All, under the rows above it)
static int saved_head(void);
#define FROW_CH (FROW_BIG ? 151 : 99) // (Comics: 15% smaller than before, still a little under the shelf's own books)
static int frow_list(int mode, int *out, int max); // (favs.c)
static vita2d_texture *frow_tex(int k, int w, int h);
static int frow_state(int k), frow_is_video(int k), frow_len(int k);
static void frow_open(int k), frow_manage(int k), frow_take(void);
static unsigned frow_ver(void);
static int fav_flies(int f); // (whether its picture is the one in the full view, or on its way there or back)
static int frow[64], nfrow, frow_all; // (frow_all: how many there are of them, when it's more than a row's worth: a last tile then, all of them on a page)
static float frow_far[64];            // (how far each was watched, or read)
#define FROW_MANY 20
#define FROW_N (nfrow + (frow_all > 0))
static void frow_page(int comic);
static float fav_far(int k);
static float frow_x, frow_v; // (where the row is along, and what's left of a flick)
static int sheet_over; // (a sheet's up over the Library: nothing under it is pressed)
static int frow_on, frow_sel; // (the row chosen with the buttons: ↑ from the row under it)
static unsigned frow_seen_ver = ~0u;
static float fav_aspect(int k); // (favs.c)
static float frow_cw(int k) { return k < 0 ? (FROW_BIG ? 107 : 84) : frow_is_video(k) ? card_w(FROW_CH, fav_aspect(k), 74, 176) : FROW_BIG ? 107 : 70; }
// (on the Comics shelf, Continue reading's books are the saved comics' size, with their covers)
// (a video is as wide as its picture's shape makes it, an upright one narrow; its name's under it)
#define LHERO_CH (FROW_BIG ? 151 : 114)
#define LHERO_H (HEAD_H + LHERO_CH + (FROW_BIG ? 12 : 27))
#define LHERO_GAP (FROW_BIG ? 12 : 14)
#define LHERO_R (FROW_BIG ? 9 : 14) // (its corners)
// (and in Episodes and Comics, after the vault's own, those being watched or read in the Browser: carry_on.c)
static int away_list(int comic, int *out, int max), away_flies(int comic, int k), away_state(int comic, int k);
static void away_words(int comic, int k, char *name, size_t nc, char *at, size_t ac, float *far_), away_open(int comic, int k), away_ask(void);
static vita2d_texture *away_tex(int comic, int k, float *in_);
static unsigned away_ver(void); // (another whenever a place in any of them is)
static unsigned away_seen;
static double resume_at(const LvItem *it); // (slideshow.c)
static void left_words(int secs, int dur, char *o, size_t cap); // (episodes.c)
static uintptr_t row_key; // (viewer_nav.c: a card of this row opened)
enum { LH_VIDEO, LH_WATCH, LH_BOOK, LH_READ }; // (lhero_kind: an item of the vault's, a video or a book; or one that isn't saved, its place in carry_on.c's lists)
#define LH_AWAY(k) (lhero_kind[k] & 1)
static int lhero[16], lhero_kind[16], nlhero, lhero_on, lhero_sel;
static float lhero_done[16]; // (how far each was watched: found when the row's made, not each frame)
static Rect lhero_at[16];    // (where each lay on the screen, drawn last)
static float lhero_w[16], lhero_off[16], lhero_len; // (how wide each is, where along the row it begins, and how long that is)
static char lhero_name[16][72], lhero_ep[16][24];   // (its show; which episode, or how much of it's left)
static float lhero_x, lhero_v;
static void lhero_build(void) {
  int had = nlhero, had_f = nfrow;
  nlhero = 0;
  nfrow = 0;
  frow_seen_ver = frow_ver();
  if (cfg.lmode != 1 && cat < 0 && !lsearch.n && !selecting && !book_inside) nfrow = frow_list(cfg.lmode, frow, 64);
  frow_all = nfrow > FROW_MANY ? nfrow : 0;
  if (frow_all) nfrow = FROW_MANY;
  for (int k = 0; k < nfrow; k++) frow_far[k] = fav_far(frow[k]);
  if (nfrow != had_f) frow_x = 0;
  away_seen = away_ver();
  if ((cfg.lmode == 0 ? nshown > 6 : cfg.lmode == 4) && cat < 0 && !lsearch.n && !selecting && !book_inside) {
    enum { MOST = 10 };
    double at[MOST];
    for (int k = 0; k < nshown; k++) {
      const int i = shown[k];
      if (!left_episode(i) || !vault.items[i].path || is_locked(i)) continue;
      const double when = resume_at(&vault.items[i]);
      int to = nlhero; // (the one watched last first)
      while (to > 0 && at[to - 1] < when) to--;
      if (to >= MOST) continue;
      if (nlhero < MOST) nlhero++;
      for (int j = nlhero - 1; j > to; j--) { at[j] = at[j - 1]; lhero[j] = lhero[j - 1]; }
      at[to] = when; lhero[to] = i;
    }
    for (int k = 0; k < nlhero; k++) lhero_kind[k] = LH_VIDEO;
  } else if (book_shelf && !book_inside && !lsearch.n && !selecting && book_read && book_count) {
    // (the Comics shelf: the books left part way, to carry on with)
    for (int k = 0; k < nshown && nlhero < 8; k++) { int i = shown[k]; if (book_read[i] > 0 && book_read[i] < book_count[i]) { lhero_kind[nlhero] = LH_BOOK; lhero[nlhero++] = i; } }
  }
  if ((cfg.lmode == 3 || cfg.lmode == 4) && cat < 0 && !lsearch.n && !selecting && !book_inside) {
    int at[8]; const int m = away_list(cfg.lmode == 3, at, 8);
    for (int k = 0; k < m && nlhero < (int)(sizeof lhero / sizeof *lhero); k++) { lhero_kind[nlhero] = cfg.lmode == 3 ? LH_READ : LH_WATCH; lhero[nlhero++] = at[k]; }
  }
  for (int k = 0; k < nlhero; k++) {
    if (LH_AWAY(k)) {
      away_words(lhero_kind[k] == LH_READ, lhero[k], lhero_name[k], sizeof lhero_name[k], lhero_ep[k], sizeof lhero_ep[k], &lhero_done[k]);
      lhero_w[k] = lhero_kind[k] == LH_READ ? 107 : 203;
      lhero_off[k] = k ? lhero_off[k - 1] + lhero_w[k - 1] + LHERO_GAP : 0;
      lhero_len = lhero_off[k] + lhero_w[k];
      continue;
    }
    const LvItem *it = &vault.items[lhero[k]];
    lhero_done[k] = lhero_kind[k] == 0 && it->duration > 0 ? fminf(1, resume_of(it) / (float)it->duration) : 0;
    if (lhero_kind[k] == 2 && book_count && book_count[lhero[k]] > 0) lhero_done[k] = fminf(1, book_read[lhero[k]] / (float)book_count[lhero[k]]);
    const int shape = vault.hot[lhero[k]].shape;
    lhero_w[k] = lhero_kind[k] == 2 ? 107 : card_w(LHERO_CH, shape ? shape / 4096.0f : 1.7778f, 84, 203);
    lhero_off[k] = k ? lhero_off[k - 1] + lhero_w[k - 1] + LHERO_GAP : 0;
    lhero_len = lhero_off[k] + lhero_w[k];
    if (lhero_kind[k] == 2) continue;
    const int ep = lv_show_split(it->name[0] ? it->name : it->file, lhero_name[k], sizeof lhero_name[k]);
    if (ep > 0) snprintf(lhero_ep[k], sizeof lhero_ep[k], "Episode %d", ep);
    else left_words(resume_of(it), (int)it->duration, lhero_ep[k], sizeof lhero_ep[k]);
  }
  if (!nlhero) lhero_on = 0;
  if (lhero_sel >= nlhero) lhero_sel = nlhero ? nlhero - 1 : 0;
  if (nlhero != had) lhero_x = 0;
}
static int saved_head(void) { return cfg.lmode == 0 && !book_inside && !book_shelf && (nfrow || nlhero); }
static float lhero_room(void) { return (nlhero ? LHERO_H : 0) + (nfrow ? FROW_H : 0) + (saved_head() ? SAVED_H : 0); }
// A video was left part way in the full view, or watched to its end: the row made again, before its picture goes home
static void rows_again(void) {
  if (!rows_due) return;
  rows_due = 0;
  const float was = lhero_room();
  lhero_build(); lgrid_build();
  const float by = lhero_room() - was;
  if (by && scroll > was) scroll = fmaxf(0, scroll + by); // (out of sight: what's in sight of the grid stays where it is)
  int k = 0;
  while (k < nlhero && (LH_AWAY(k) || item_key(lhero[k]) != row_key)) k++;
  if (k == nlhero) row_key = 0; // (it isn't in the row any more: home to its card in the grid)
}
// the Favorited row, at the top of the page (y: where the page starts on screen); -1 when one was opened
static int frow_draw(float y) {
  if (!nfrow) return 0;
  frow_take();
  float total = 0;
  for (int k = 0; k < FROW_N; k++) total += frow_cw(k < nfrow ? frow[k] : -1) + 12;
  float maxx = fmaxf(0, total - 12 - (LIB_AW));
  const int held = in.touching && in.down_y > y + HEAD_H - 2 && in.down_y < y + HEAD_H + FROW_CH;
  if (held && abs(in.tx - in.down_x) > abs(in.ty - in.down_y)) { scroll_drag(&frow_x, -in.drag_dx, maxx); frow_v = 0; }
  if (in.flicked && in.down_y > y + HEAD_H - 2 && in.down_y < y + HEAD_H + FROW_CH && fabsf(in.fvx) > fabsf(in.fvy)) frow_v = -in.fvx * 1.4f;
  if (!held && !frow_on) scroll_run(&frow_x, &frow_v, maxx);
  if (y + FROW_H < TOP - 4) return 0;
  section_head(LIB_LX, y + 21, "sec_heart", "Favorited", frow_all ? frow_all : nfrow);
  const float along = floorf(frow_x + 0.5f);
  SCROLLED(along - frow_x, 0);
  float x = LIB_LX - along, cy = y + HEAD_H, ring_x = -1, ring_w = 0;
  for (int j = 0; j < nfrow; j++) {
    int k = frow[j];
    float cw = frow_cw(k);
    if (x < W && x + cw > 0 && !(fav_flies(k) && fly_card(&wfly, wfly.id, x, cy, cw, FROW_CH))) {
      GROUP(0, 0, sink(key_of(11, j, 1), in.touching && !in.moved && !sheet_over && in.down_x >= x && in.down_x < x + cw && in.down_y >= cy && in.down_y < cy + FROW_CH), x + cw / 2, cy + FROW_CH / 2.0f, 1);
      vita2d_texture *t = frow_tex(k, (int)cw, FROW_CH);
      rrect_round(x + 2, cy + 4, cw, FROW_CH, 9, RGBA(0, 0, 0, 90));
      if (t) draw_cover_round(t, x, cy, cw, FROW_CH, 9, RGBA(255, 255, 255, 255));
      else if (frow_state(k) == 3) blank_card(x, cy, cw, FROW_CH, 9, frow_is_video(k) ? "Video" : "Comic");
      else skeleton(x, cy, cw, FROW_CH, 9);
      // (a video's length, a comic's pages: no heart (they all are), no title (the row kept tight))
      if (frow_on && j == frow_sel) { ring_x = x; ring_w = cw; }
      if (frow_far[j] > 0) foot_bar(x, cy, cw, FROW_CH, 9, 4, frow_far[j], RGBA(24, 20, 26, 170), ACC);
      int len = frow_len(k);
      if (len > 0) {
        char lb[16];
        if (frow_is_video(k)) snprintf(lb, sizeof lb, len >= 3600 ? "%d:%02d:%02d" : "%d:%02d", len >= 3600 ? len / 3600 : len / 60, len >= 3600 ? len / 60 % 60 : len % 60, len % 60);
        else snprintf(lb, sizeof lb, "%d p", len);
        int tw = text_w(12, lb);
        rrect(x + cw - tw - 14, cy + FROW_CH - 24, tw + 10, 18, 9, RGBA(0, 0, 0, 150));
        text(x + cw - tw - 9, cy + FROW_CH - 10, TEXT, 12, lb);
      }
      if (lsheet == LS_NONE && in.tap_y > TOP && in.tap_y < H - BAR && hit((int)x, (int)cy, (int)cw, FROW_CH)) { sfx(SFX_OPEN); in.tap = 0; frow_open(k); return -1; }
      // (held: the Favourites page, where it's made available offline or taken off)
      if (lsheet == LS_NONE) charge_at(in.down_x >= x && in.down_x < x + cw && in.down_y >= cy && in.down_y < cy + FROW_CH);
      if (lsheet == LS_NONE && in.touching && !in.moved && just(in.down_frame, 30) && in.down_x >= x && in.down_x < x + cw && in.down_y >= cy && in.down_y < cy + FROW_CH) { charge_end(); touch_used(); sfx(SFX_OPEN); frow_manage(k); return -1; }
    }
    x += cw + 12;
  }
  if (frow_all && x < W && x > -120) { // (the last tile: all of them, on a page of their own)
    const float cw = frow_cw(-1), lt = on_off(key_of(11, 90, 1), frow_on && frow_sel == nfrow), mid = cy + FROW_CH / 2.0f;
    GROUP(0, 0, sink(key_of(11, 91, 1), in.touching && !in.moved && !sheet_over && in.down_x >= x && in.down_x < x + cw && in.down_y >= cy && in.down_y < cy + FROW_CH), x + cw / 2, mid, 1);
    rrect_round(x, cy, cw, FROW_CH, 9, mix_col(mix_col(SURF, TEXT, 0.10f), ACC, 0.35f * lt));
    rrect_round(x + 1, cy + 1, cw - 2, FROW_CH - 2, 8, mix_col(SURF, mix_col(SURF2, ACC, 0.22f), lt));
    circle(x + cw / 2, mid - 12, 18, mix_col(mix_col(SURF2, TEXT, 0.06f), ACC, lt));
    icon_sc("chev_r", x + cw / 2 + 1 + 3 * lt, mid - 12, 0.8f, mix_col(TEXT, RGBA(20, 12, 16, 255), lt));
    char al[24]; snprintf(al, sizeof al, "All %d", frow_all);
    text_center(x + cw / 2, mid + 29, TEXT, 14, al);
    if (frow_on && frow_sel == nfrow) { ring_x = x; ring_w = cw; }
    if (lsheet == LS_NONE && in.tap_y > TOP && in.tap_y < H - BAR && hit((int)x, (int)cy, (int)cw, FROW_CH)) { sfx(SFX_OPEN); in.tap = 0; frow_page(cfg.lmode == 3); return -1; }
  }
  if (ring_x > -1 && lsheet == LS_NONE) focus_ring_box(ring_x, cy, ring_w, FROW_CH, 9);
  return 0;
}
// (nothing saved under the rows, Favorited and Continue: there's no card to come up from. Any arrow is into the first of them
//  then, and below the last there's nothing. Such a page had rows no button got to)
#define ARROWS (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)
static int rows_alone(void) { return !nshown && !book_inside; }
// its buttons (before the hero row's): 1 if it took them, 2 if one was opened
static int frow_input(void) {
  if (!nfrow) { frow_on = 0; return 0; }
  // (a finger on the screen: touch takes over, the row lets go of the D-pad's choice; held, it pulled
  //  the page back to the top every frame and a drag fought it)
  if (in.touching || in.back_on) frow_on = 0;
  if (frow_sel >= FROW_N) frow_sel = FROW_N - 1;
  if (!frow_on) {
    int from_hero = nlhero && lhero_on, from_grid = !nlhero && sel >= 0 && sel < lgrid.n && lgrid.row[sel] == 0;
    if (((in.pressed & SCE_CTRL_UP) && (from_hero || from_grid)) || (rows_alone() && !lhero_on && (in.pressed & ARROWS))) {
      frow_on = 1; lhero_on = 0; sfx(SFX_TICK);
      in.pressed &= ~ARROWS;
      return 1;
    }
    return 0;
  }
  if (in.pressed & SCE_CTRL_RIGHT) { if (frow_sel < FROW_N - 1) { frow_sel++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_LEFT) { if (frow_sel > 0) { frow_sel--; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_DOWN) { if (nlhero || !rows_alone()) { frow_on = 0; if (nlhero) lhero_on = 1; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_CIRCLE) { frow_on = 0; sfx(SFX_BACK); }
  int open = (in.pressed & SCE_CTRL_CROSS) != 0, manage = (in.pressed & SCE_CTRL_TRIANGLE) != 0;
  in.pressed &= ~(SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP | SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_SQUARE | SCE_CTRL_TRIANGLE);
  glide(&scroll, 0, 0.3f, 0.3f); // (in sight)
  // (the chosen one in sight along the row)
  float at = 0;
  for (int j = 0; j < frow_sel; j++) at += frow_cw(frow[j]) + 12;
  float total = 0;
  for (int j = 0; j < FROW_N; j++) total += frow_cw(j < nfrow ? frow[j] : -1) + 12;
  float want_x = at - (LIB_AW - frow_cw(frow_sel < nfrow ? frow[frow_sel] : -1)) / 2, maxx = fmaxf(0, total - 12 - (LIB_AW));
  if (want_x > maxx) want_x = maxx;
  if (want_x < 0) want_x = 0;
  glide(&frow_x, floorf(want_x), 0.25f, 0.3f); frow_v = 0;
  if ((open || manage) && frow_sel >= nfrow) { sfx(SFX_OPEN); frow_page(cfg.lmode == 3); return 2; }
  if (open) { sfx(SFX_OPEN); frow_on = 0; frow_open(frow[frow_sel]); return 2; }
  if (manage) { sfx(SFX_OPEN); frow_on = 0; frow_manage(frow[frow_sel]); return 2; }
  return 1;
}
// its input (before the grid's): 1 if it took the buttons this frame
static int lhero_input(void) {
  if (!nlhero) return 0;
  if (in.touching || in.back_on) lhero_on = 0; // (as the Favorited row's: touch, or the rear pad, takes over)
  if (!lhero_on) {
    if (rows_alone() && !frow_on && (in.pressed & ARROWS)) { lhero_on = 1; sfx(SFX_TICK); in.pressed &= ~ARROWS; return 1; }
    // (↑ from the first row of the grid: into it)
    if ((in.pressed & SCE_CTRL_UP) && sel >= 0 && sel < lgrid.n && lgrid.row[sel] == 0) {
      lhero_on = 1; sfx(SFX_TICK);
      // (the card nearest above)
      const float cx = lgrid.r[sel].x + lgrid.r[sel].w / 2 + lhero_x - LIB_LX;
      lhero_sel = 0;
      while (lhero_sel < nlhero - 1 && cx > lhero_off[lhero_sel] + lhero_w[lhero_sel] + LHERO_GAP / 2) lhero_sel++;
      in.pressed &= ~SCE_CTRL_UP;
      return 1;
    }
    return 0;
  }
  if (in.pressed & SCE_CTRL_RIGHT) { if (lhero_sel < nlhero - 1) { lhero_sel++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_LEFT) { if (lhero_sel > 0) { lhero_sel--; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_DOWN) { if (rows_alone()) sfx_bump(); else { lhero_on = 0; sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_CIRCLE) { lhero_on = 0; sfx(SFX_BACK); }
  int open = (in.pressed & SCE_CTRL_CROSS) != 0;
  in.pressed &= ~(SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP | SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_SQUARE | SCE_CTRL_TRIANGLE);
  glide(&scroll, 0, 0.3f, 0.3f); // (in sight)
  if (open && LH_AWAY(lhero_sel)) { away_open(lhero_kind[lhero_sel] == LH_READ, lhero[lhero_sel]); return 2; }
  if (open) {
    for (int k = 0; k < nshown; k++) if (shown[k] == lhero[lhero_sel]) { lhero_on = 0; row_key = item_key(shown[k]); lib_open(k); return 2; }
  }
  return 1;
}
// One of the row's, w x h at x, y (t: its picture, if it's here; on: chosen): a book's cover, with its spine and the pages
// read along its foot; or a video's, a play button in round glass on it, how far it got along its foot, its show and its
// episode under it
static void lhero_card(int k, float x, float y, float w, float h, vita2d_texture *t, int on) {
  const int i = lhero[k], book = lhero_kind[k] >= LH_BOOK, away_ = LH_AWAY(k);
  if (book) rrect_round(x + 2, y + 4, w, h, LHERO_R, RGBA(0, 0, 0, 90));
  if (t) draw_cover_round(t, x, y, w, h, LHERO_R, RGBA(255, 255, 255, 255));
  else if ((away_ ? away_state(book, i) : tstate[i]) == 3) blank_card(x, y, w, h, LHERO_R, away_ ? NULL : "No picture");
  else skeleton(x, y, w, h, LHERO_R);
  if (away_) { // (it isn't in the vault: a save's icon, struck through)
    SOFT(0);
    circle(x + 19, y + 19, 13, RGBA(0, 0, 0, 165));
    icon_sc("save_off", x + 19, y + 18.5f, 0.68f, RGBA(176, 172, 180, 255));
  }
  if (book) {
    if (t) grad(x, y + 4, 12, h - 8, RGBA(0, 0, 0, 255), 130, 0, 1);
    rrect(x + 6, y + h - 10, w - 12, 4, 2, RGBA(0, 0, 0, 170));
    rrect(x + 6, y + h - 10, (w - 12) * lhero_done[k], 4, 2, ACC);
    char pb[24];
    if (away_) snprintf(pb, sizeof pb, "%s", lhero_ep[k]);
    else if (!book_count || !book_read) return;
    else snprintf(pb, sizeof pb, "%d/%d", book_read[i], book_count[i]);
    const int tw = text_w(12, pb) < (int)w - 54 ? text_w(12, pb) : (int)w - 54;
    rrect(x + w - tw - 14, y + 6, tw + 10, 18, 9, RGBA(0, 0, 0, 160)); text_fit(x + w - tw - 9, y + 20, TEXT, 12, pb, tw + 1);
    return;
  }
  const float L = on_off(key_of(11, k, 3), on), r = 20 + 2.5f * L;
  { SOFT(L > 0 && L < 1);
    circle(x + w / 2, y + h / 2, r, mix_col4(RGBA(104, 100, 108, 158), with_alpha(ACC, 225), L));
    round_tri(x + w / 2 + 1.5f, y + h / 2, 8.5f + L, RGBA(255, 255, 255, 255)); }
  if (lhero_done[k] > 0) foot_bar(x, y, w, h, LHERO_R, 5, lhero_done[k], RGBA(24, 20, 26, 170), RGBA(255, 255, 255, 255));
  const int ew = w >= 150 && lhero_ep[k][0] ? text_w(13, lhero_ep[k]) : 0; // (an upright one has room for its name only)
  title_fit(x + 1, y + h + 18, TEXT, 16, lhero_name[k], (int)w - (ew ? ew + 11 : 1));
  if (ew) text(x + w - ew - 1, y + h + 18, DIM, 13, lhero_ep[k]);
}
// drawn at the top of the page (y: where the page starts on screen); the thumbnails it needs go in want
static int lhero_draw(float y, int *want, int nwant_max) {
  if (!nlhero || y + LHERO_H < TOP - 4) return 0;
  int nw = 0;
  const float maxx = fmaxf(0, lhero_len - LIB_AW), cy = y + HEAD_H, h = LHERO_CH;
  // where along: the chosen one in sight
  if (lhero_on) {
    glide(&lhero_x, floorf(fmaxf(0, fminf(maxx, lhero_off[lhero_sel] - (LIB_AW - lhero_w[lhero_sel]) / 2))), 0.25f, 0.3f); lhero_v = 0;
  }
  const int held = in.touching && in.down_y > cy - 2 && in.down_y < y + LHERO_H;
  if (held && abs(in.tx - in.down_x) > abs(in.ty - in.down_y)) { scroll_drag(&lhero_x, -in.drag_dx, maxx); lhero_v = 0; }
  if (in.flicked && in.down_y > cy - 2 && in.down_y < y + LHERO_H && fabsf(in.fvx) > fabsf(in.fvy)) lhero_v = -in.fvx * 1.4f;
  if (!held && !lhero_on) scroll_run(&lhero_x, &lhero_v, maxx);
  section_head(LIB_LX, y + 21, lhero_kind[0] < LH_BOOK ? "sec_play" : "sec_book", lhero_kind[0] < LH_BOOK ? "Continue watching" : "Continue reading", nlhero);
  const float along = floorf(lhero_x + 0.5f);
  SCROLLED(along - lhero_x, 0);
  float ring_x = -1, ring_w = 0;
  for (int k = 0; k < nlhero; k++) {
    const float x = LIB_LX + lhero_off[k] - along, w = lhero_w[k];
    if (x > W || x + w < 0) continue;
    GROUP(0, 0, sink(key_of(11, k, 2), in.touching && !in.moved && !sheet_over && in.down_x >= x && in.down_x < x + w && in.down_y >= cy && in.down_y < cy + h), x + w / 2.0f, cy + h / 2.0f, 1);
    const int i = lhero[k];
    if (LH_AWAY(k)) {
      const int rd = lhero_kind[k] == LH_READ;
      if (away_flies(rd, i) && fly_card(&wfly, wfly.id, x, cy, w, h)) continue;
      float in_ = 1;
      vita2d_texture *t = away_tex(rd, i, &in_);
      lhero_card(k, x, cy, w, h, t, lhero_on && k == lhero_sel);
      if (lhero_on && k == lhero_sel) { ring_x = x; ring_w = w; }
      if (lsheet == LS_NONE && hit((int)x, (int)cy, (int)w, (int)(y + LHERO_H - 4 - cy)) && in.tap_y > TOP && in.tap_y < H - BAR) { in.tap = 0; away_open(rd, i); return -1; }
      continue;
    }
    twice_at(k, i);
    lhero_at[k] = on_screen(x, cy, w, h);
    const int away = fly_card(&lfly, item_key(i) + 1, x, cy, w, h); // (its picture's in the full view)
    thumb_ask_in(i, w, h, want, &nw, nwant_max, 1); // (one decoded ahead is there at once)
    if (!away) lhero_card(k, x, cy, w, h, thumb_of(i), lhero_on && k == lhero_sel);
    if (away) continue;
    if (lhero_on && k == lhero_sel) { ring_x = x; ring_w = w; }
    if (hit((int)x, (int)cy, (int)w, (int)(y + LHERO_H - 4 - cy)) && in.tap_y > TOP && in.tap_y < H - BAR) {
      for (int j = 0; j < nshown; j++) if (shown[j] == i) { lhero_on = 0; row_key = item_key(i); lib_open(j); return -1; }
    }
  }
  if (ring_x > -1 && lsheet == LS_NONE) focus_ring_round(ring_x, cy, ring_w, h, LHERO_R);
  return nw;
}

// What the page shows first, noted while it's shown: it's what it begins with the next time (ahead.c)
static void first_note(void) {
  FirstCard f[FIRST_N];
  int n = 0, stills = 0;
  memset(f, 0, sizeof f);
  for (int k = 0; k < nlhero + nshown && n < FIRST_N - 16; k++) {
    if (k < nlhero ? LH_AWAY(k) || k >= 8 : k - nlhero >= lgrid.n) continue;
    const int i = k < nlhero ? lhero[k] : shown[k - nlhero];
    const Pic *p = tray_pic(&lib_tray, slot_of, i);
    const Rect r = k < nlhero ? (Rect){0, 0, lhero_w[k], LHERO_CH} : lgrid.r[k - nlhero];
    const Want w = card_want(i, p ? p->ah : card_pic_h(r.w, r.h, pic_aspect(&vault.items[i])), 0);
    f[n++] = (FirstCard){w.k.name, w.k.kind, (uint16_t)w.w, (uint16_t)w.h};
  }
  stills = n;
  for (int k = 0; k < nshown && k < lgrid.n && k < stills && n < FIRST_N; k++) {
    const LvItem *it = &vault.items[shown[k]];
    int cw, ch;
    if ((!is_video(it) && !is_gif(it)) || is_locked(shown[k])) continue;
    const LoopOf o = loop_of(0, shown[k]);
    loop_cell(&o, (float)ROW_H, &cw, &ch);
    f[n++] = (FirstCard){loop_name(0, shown[k]), KIND_MOVES(cw, ch), 0, 0};
  }
  if (!lock_now(&mx)) return;
  if (n != first_n || memcmp(f, first_is, (size_t)n * sizeof *f)) { memcpy(first_is, f, (size_t)n * sizeof *f); first_n = n; first_new = 1; }
  pthread_mutex_unlock(&mx);
}

// The thick scroll bar (Settings'): a dark rounded tube, lit faintly down its middle, with ▲ and ▼
// at its ends and a short handle of the accent; while dragged, a bubble beside the handle says where
// (a section). f: 0 at the top, 1 at the foot. (The Library has none: its page is moved by touch, the
// sticks and the D-pad.)
static void tube_bar(float x, float bt, float bh2, float f, int drag, const char *label) {
  const float grab = on_off(key_of(38, 2, 0), drag), tw2 = 25 + 1.25f * grab; // (a finger on it: a little bigger)
  x -= 1.25f * grab;
  unsigned dk = with_alpha(mix_col(with_alpha(BG, 255), RGBA(0, 0, 0, 255), 0.35f), 255);
  rrect(x - 1, bt - 21, tw2 + 2, bh2 + 42, 13, RGBA(0, 0, 0, 140));
  rrect(x, bt - 20, tw2, bh2 + 40, 12, mix_col(dk, TEXT, 0.10f));
  { // (lit faintly down its middle, shaded at its top: it's hollow)
    const float m = x + tw2 / 2;
    grad(x + 2, bt - 12, m - x - 2, bh2 + 24, TEXT, 0, 30, 1);
    grad(m, bt - 12, m - x - 2, bh2 + 24, TEXT, 30, 0, 1);
    shade_box(roundf(x) + 1, bt - 19, tw2 - 2, bh2 + 38, 14, 1, 26, RGBA(0, 0, 0, 110), 0);
  }
  { float cx = x + tw2 / 2, cy = bt - 13; for (int r = 0; r < 5; r++) vita2d_draw_rectangle(cx - 0.5f - r, cy + r, 1 + r * 2, 1, with_alpha(TEXT, 130)); } // (▲)
  { float cx = x + tw2 / 2, cy = bt + bh2 + 9; for (int r = 0; r < 5; r++) vita2d_draw_rectangle(cx - 4.5f + r, cy + r, 9 - r * 2, 1, with_alpha(TEXT, 130)); } // (▼)
  f = fminf(1, fmaxf(0, f));
  float th2 = 30, ty2 = bt + (bh2 - th2) * f;
  float g = 2 * grab, hx = x + 3 - g, hw = tw2 - 6 + g * 2;
  SOFT(ty2 != floorf(ty2) || g != floorf(g));
  rrect(hx, ty2 + 2, hw, th2, 9, RGBA(0, 0, 0, 100));
  rrect(hx, ty2, hw, th2, 9, mix_col(ACC, RGBA(0, 0, 0, 255), 0.35f));
  { // (rounder towards its middle, and light along it)
    const float m = hx + hw / 2;
    grad(hx + 1, ty2 + 4, hw / 2 - 1, th2 - 8, ACC, 0, 255, 1);
    grad(m, ty2 + 4, hw / 2 - 1, th2 - 8, ACC, 255, 0, 1);
    grad(m - hw * 0.26f, ty2 + 4, hw * 0.18f, th2 - 8, RGBA(255, 255, 255, 255), 0, 90, 1);
    grad(m - hw * 0.08f, ty2 + 4, hw * 0.18f, th2 - 8, RGBA(255, 255, 255, 255), 90, 0, 1);
  }
  for (int r = -1; r <= 1; r++) vita2d_draw_rectangle(hx + 5, ty2 + th2 / 2 + r * 4, hw - 10, 1, with_alpha(mix_col(ACC, RGBA(0, 0, 0, 255), 0.5f), 200)); // (ridges)
  static char said[48]; // (the part it's in, in a bubble beside it, which comes out of it and goes back in)
  if (label && label[0]) snprintf(said, sizeof said, "%s", label);
  if (grab > 0 && said[0]) {
    const float bw2 = follow(key_of(38, 2, 1), text_w(15, said) + 28), bx2 = x - bw2 - 10, by2 = ty2 + th2 / 2 - 17;
    GROUP(0, 0, 0.8f + 0.2f * grab, x, by2 + 17, grab);
    rrect(bx2, by2, bw2, 34, 12, RGBA(0, 0, 0, 160));
    for (int r = 0; r < 6; r++) vita2d_draw_rectangle(bx2 + bw2, by2 + 11 + r, 6 - r, 1, RGBA(0, 0, 0, 160)); // (its point)
    roll_text(key_of(38, 2, 2), bx2 + 14, by2 + 23, TEXT, 15, said, 0);
  }
}

static void lib_fly_draw(void); // (viewer_nav.c)
static void web_fly_draw(void); // (web.c: a favourite's, from its row)
static int last_top_row = -1;
// the card under a point on the screen, or -1
static int lib_card_at(int px, int py) {
  for (int k = grid_first(&lgrid, scroll - 8); k < lgrid.n && k < nshown; k++) {
    Rect r = lgrid.r[k];
    float ry = TOP + LIB_PAD + r.y - scroll;
    if (ry > H) break;
    if (px >= r.x && px < r.x + r.w && py >= ry && py < ry + r.h) return k;
  }
  return -1;
}
static Cards lib_cards; // (the grid's)
// Where a book's card lies on the screen, as it was drawn last: in the row over the grid (row), or in the grid; w 0: it isn't there
static Rect lib_card_of(int i, int row) {
  for (int k = 0; row && k < nlhero; k++) if (!LH_AWAY(k) && lhero[k] == i) return lhero_at[k];
  for (int k = 0; !row && k < CARDS_MAX; k++) {
    const Card *c = &lib_cards.c[k];
    if (c->id == item_key(i) && c->seen && drawn_no - c->seen <= 2) return (Rect){c->cx - c->w / 2, c->cy - c->h / 2, c->w, c->h};
  }
  return (Rect){0, 0, 0, 0};
}
// The cards' size (0 small, 1, 2 large): its button's nine little tiles go together into four, into one, and apart again, as the cards
// themselves go to their new places in a wave from it, each swinging a little into its own
static unsigned size_at; static Rect size_from[9], size_now[9]; // (from: where the tiles were, each as a share of the square)
static void resize_to(int ns, float x, float y) {
  memcpy(size_from, size_now, sizeof size_from); lf.size = ns; size_at = now_at();
  pop_hit(1); cards_wave_from(x, y);
  relayout(); // (the same cards, a new size: not filtered and sorted again)
  sfx_ex(SFX_TOGGLE, ns == 0 ? 336 : ns == 1 ? 284 : 226, 100, 0, 0);                            // (the smaller the cards, the higher)
  sfx_ex(SFX_SELECT, ns == 0 ? 384 : ns == 1 ? 320 : 256, 55, 130, 90);                          // (and as they land)
  say(SIZES[ns]);
}
static Rect size_tile(int size, int k, float a) { // (where tile k of the nine is, in a square a across, its middle at 0, 0)
  const int c = k % 3, r = k / 3, n = size == 0 ? 3 : size == 1 ? 2 : 1;
  const float gap = a * (size == 0 ? 0.11f : 0.13f), w = (a - gap * (n - 1)) / n;
  const int cc = size == 0 ? c : size == 1 ? c > 0 && (c > 1 || r == 1) : 0, rr = size == 0 ? r : size == 1 ? r > 0 && (r > 1 || c == 1) : 0;
  return (Rect){cc * (w + gap) - a / 2, rr * (w + gap) - a / 2, w, w};
}
static int size_button(float cx, float d) {
  const float held = sink(key_of(1, 9001, 1), in.touching && !in.moved && fabsf(in.down_x - cx) < d / 2 + 4 && in.down_y < LB_C + d / 2 + 6), sc = pop_sc(1) * held, cy = LB_C, a = 19.5f * sc * d / INSET_D;
  pop_ring(1, cx, cy, d / 2, ACC);
  inset_well(cx, cy, d * sc, ACC);
  const int going = size_at && run(size_at, 40) < 1;
  if (!going) size_at = 0;
  SOFT(going || sc != 1);
  for (int k = 0; k < 9; k++) {
    const Rect to = size_tile(lf.size, k, 1);
    Rect t = to;
    if (going) { // (from the middle outwards, each past its place and back)
      const Rect was = size_from[k];
      const float e = cv_back(run(size_at + (unsigned)(k == 4 ? 0 : k % 2 ? 3 : 6), 26));
      t = (Rect){was.x + (to.x - was.x) * e, was.y + (to.y - was.y) * e, fmaxf(0.1f, was.w + (to.w - was.w) * e), fmaxf(0.1f, was.h + (to.h - was.h) * e)};
    }
    size_now[k] = t;
    rrect_round(cx + t.x * a, cy + t.y * a, t.w * a, t.h * a, fminf(t.w * a / 2, 1.4f + t.w * a * 0.14f), ACC);
  }
  return hit(cx - d / 2 - 4, cy - d / 2 - 6, d + 8, d + 12);
}
static void draw_library(void) {
  float content = lgrid.height + LIB_PAD + 6;
  float view_h = H - TOP - BAR;
  float max_scroll = fmaxf(0, content - view_h);
  // a sheet open: the grid stays drawn but doesn't take the buttons or touch
  if (side_gesture()) { in.tap = 0; in.touching = 0; in.flicked = 0; }
  if (search_on) { in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0; in.ly = 0; in.lx = 0; in.dbl = 0; } // (these cards are about to be others)
  Input saved_in = in;
  int sheet_up = lsheet != LS_NONE || side_open; // (the tags on their way out: what's tapped meanwhile is for the grid)
  if (sheet_up) { in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0; in.ly = 0; in.lx = 0; in.dbl = 0; }
  // (the left stick moves the selection, as the D-pad: before the Favorited and hero rows take their
  //  buttons, so it goes up into them, along them and back down as the D-pad does)
  in.pressed |= stick_dirs(); // (a sheet up: the stick is cleared above, so this lets go of its repeat)
  static Hold lhold;
  if (lhold.on) in.pressed &= ~(SCE_CTRL_UP | SCE_CTRL_DOWN); // (held up or down: hold_run, below)
  if (!sheet_up && frow_input() == 2) { in = saved_in; return; }
  if (!sheet_up && lhero_input() == 2) { in = saved_in; return; }
  int open_now = sheet_up ? 0 : lib_cross();

  // --- moving: touch drag and flick, the stick, the D-pad selection ---
  // (two fingers pinched apart or together: the cards a size bigger or smaller, the three sizes the
  //  previews are made for; the card between the fingers stays where it is)
  {
    static float pd0;
    if (!sheet_up && in.tcount >= 2 && !book_shelf) {
      float d = hypotf(in.t2x - in.tx, in.t2y - in.ty);
      if (pd0 <= 0) pd0 = d;
      else if (d > pd0 * 1.35f || d < pd0 * 0.74f) {
        int step = d > pd0 ? 1 : -1, ns = lf.size + step;
        pd0 = d;
        if (ns >= 0 && ns <= 2) {
          float mx = (in.tx + in.t2x) / 2.0f, my = (in.ty + in.t2y) / 2.0f;
          // the card under the fingers, and where it is on screen
          int anchor = -1;
          float ay = my;
          for (int k = grid_first(&lgrid, scroll - 8); k < lgrid.n; k++) {
            Rect r = lgrid.r[k];
            float ry = TOP + LIB_PAD + r.y - scroll;
            if (ry > H) break;
            if (mx >= r.x && mx < r.x + r.w && my >= ry && my < ry + r.h) { anchor = k; ay = ry; break; }
          }
          if (anchor < 0) anchor = sel;
          resize_to(ns, mx, my); // (its button does as a tap on it has it do)
          if (anchor >= 0 && anchor < lgrid.n) { scroll = TOP + LIB_PAD + lgrid.r[anchor].y - ay; sel = anchor; }
        }
      }
      in.touching = 0; in.tap = 0; in.flicked = 0; // (a pinch isn't a scroll or a tap)
    } else if (in.tcount < 2) pd0 = 0;
  }
  // (a sideways drag in the hero row moves it, not the page)
  float hoff = nfrow ? FROW_H : 0;
  int hero_drag = (nlhero && in.touching && in.down_y > TOP + LIB_PAD - scroll + hoff + 24 && in.down_y < TOP + LIB_PAD - scroll + hoff + 24 + LHERO_CH && abs(in.tx - in.down_x) > abs(in.ty - in.down_y))
                || (nfrow && in.touching && in.down_y > TOP + LIB_PAD - scroll + 24 && in.down_y < TOP + LIB_PAD - scroll + 24 + FROW_CH && abs(in.tx - in.down_x) > abs(in.ty - in.down_y));
  // (choosing many: a drag that starts sideways on a card paints the choice over every card it
  //  crosses; up and down still scroll)
  {
    static int painting, paint_val;
    if (!in.touching) painting = 0;
    else if (selecting && picked && !painting && in.moved && fabsf((float)(in.tx - in.down_x)) > 14 && fabsf((float)(in.tx - in.down_x)) > 1.5f * fabsf((float)(in.ty - in.down_y))) {
      int k0 = lib_card_at(in.down_x, in.down_y);
      if (k0 >= 0) { painting = 1; paint_val = !picked[shown[k0]]; picked[shown[k0]] = paint_val; npicked += paint_val ? 1 : -1; sfx_toggle(paint_val); }
    }
    if (painting) {
      int k = lib_card_at(in.tx, in.ty);
      if (k >= 0 && picked[shown[k]] != paint_val) { picked[shown[k]] = paint_val; npicked += paint_val ? 1 : -1; sfx(SFX_TICK); }
      in.drag_dy = 0; in.flicked = 0; in.tap = 0;
    }
  }
  if (in.touching && in.ty > TOP && in.ty < H - BAR && !hero_drag) { scroll_drag(&scroll, -in.drag_dy, max_scroll); scroll_v = 0; }
  if (in.flicked && in.down_y > TOP && !(nlhero + nfrow && fabsf(in.fvx) > fabsf(in.fvy))) scroll_v = -in.fvy * 1.6f;
  if (in.bdy) scroll_drag(&scroll, -in.bdy * 1.5f, max_scroll);
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP)) {
    int v = sel_in_view(&lgrid, sel, scroll, view_h);
    if (v >= 0 && v != sel) { sel = v; in.pressed &= ~(SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP); sfx(SFX_TICK); }
  }
  int before = sel;
  if (in.pressed & SCE_CTRL_RIGHT) sel++;
  if (in.pressed & SCE_CTRL_LEFT) sel--;
  if (sel >= nshown) sel = nshown - 1;
  if (sel < 0) sel = 0;
  if (in.pressed & SCE_CTRL_DOWN) sel = grid_move(&lgrid, sel, 1);
  if (in.pressed & SCE_CTRL_UP) sel = grid_move(&lgrid, sel, -1);
  if (locate_item >= 0) { // (asked from the Browser: the saved one found, chosen and scrolled to)
    for (int k = 0; k < nshown; k++) if (shown[k] == locate_item) { sel = k; before = -1; locate_at = frame_no ? frame_no : 1; break; }
    locate_item = -1;
  }
  // (the chosen card brought into sight by gliding the page there, not a jump)
  static Glide glide;
  if (sel == before && nshown && (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP))) sfx_bump(); // (already at the end that way)
  if (sel != before && sel >= 0 && sel < lgrid.n) {
    if (before >= 0) sfx(SFX_TICK);
    Rect r = lgrid.r[sel];
    glide_see(&glide, scroll, scroll_v, r.y, r.y + r.h + 10, view_h, max_scroll);
    if (before >= 0 && before < lgrid.n && fabsf(r.y - lgrid.r[before].y) > 8) chrome_lead(r.y > lgrid.r[before].y ? 1 : -1, max_scroll);
  }
  if (in.touching || frow_on || lhero_on) glide.on = 0;
  // (by a spring: held down, the D-pad moves the page on without a stop at every row)
  {
    const int was = sel;
    sel = hold_run(&lhold, &lgrid, sel, sheet_up || search_on || frow_on || lhero_on || page_behind ? 0 : hold_push(), &scroll, &scroll_v, view_h, max_scroll, &glide);
    if (sel != was) { sfx(SFX_TICK); chrome_lead(lhold.dir, max_scroll); }
  }
  if (lhold.on || glide_run(&glide, &scroll, &scroll_v, max_scroll)) {}
  else if (!in.touching && !in.bdy) scroll_run(&scroll, &scroll_v, max_scroll);
  // (the full picture of the card rested on, or touched, decoded ahead: opening it is then at once)
  {
    int want = -1;
    if (in.touching && !in.moved && frame_no - in.down_frame >= 2) { int k = lib_card_at(in.down_x, in.down_y); if (k >= 0 && k < nshown) want = shown[k]; }
    else if (!in.touching && sel >= 0 && sel < nshown && frame_no - lib_sel_at > 10 && fabsf(scroll_v) < 1 && !page_behind) want = shown[sel];
    const int comic = want >= 0 && is_comic(want);
    if (!page_behind) lc_ahead(comic && !selecting ? want : -1);
    if (want >= 0 && !comic && want != big_item && big_pref_item < 0 && !selecting) big_ahead(want);
  }
  {
    static float last;
    if (!sheet_up) chrome_follow(scroll - last, scroll);
    if (sheet_up) chrome_target = 0;
    last = scroll;
  }

  PT("lib: moving");
  // --- the grid ---
  int first = grid_first(&lgrid, scroll - 8);
  // (a soft tick each time a row of pictures passes the top, as the Vita's own lists do)
  // (a row going by: a tick, while the stick moves the page or it's been flung; the ticks follow the
  //  speed (sfx.c), and a fast run that stops gets one soft landing tick)
  {
    int coasting = !in.touching && !lhold.on && fabsf(scroll_v) > 3;
    if (first < lgrid.n && lgrid.row[first] != last_top_row) { if (last_top_row >= 0 && coasting) sfx(SFX_TICK); last_top_row = lgrid.row[first]; }
    if (!in.ly && !coasting && !in.touching) sfx_scroll_settle();
  }
  int wanted[64], nw = 0, last = first;
  // (flung fast: the cards in passing aren't decoded for nothing, they show their loading rings; the
  //  ones where it'll stop are asked for instead, below)
  int flinging = fabsf(scroll_v) > 30;
  float fr_x = -9, fr_y = 0, fr_w = 0, fr_h = 0;
  int anew = 0;
  { // (the grid filled anew: another mode, order, category or search, or another vault: its cards come in in turn)
    static int s_mode = -9, s_sort = -9, s_cat = -9, s_smart = -9, s_vault = -9, s_book = -9; static char s_q[64];
    if (s_mode != cfg.lmode || s_sort != cfg.sort || s_cat != cat || s_smart != smart || s_vault != (int)vault_no || s_book != book_inside || strncmp(s_q, query, sizeof s_q - 1)) {
      s_mode = cfg.lmode; s_sort = cfg.sort; s_cat = cat; s_smart = smart; s_vault = (int)vault_no; s_book = book_inside; snprintf(s_q, sizeof s_q, "%s", query);
      anew = 1;
    }
    static int s_sel = -1;
    if (sel != s_sel) { s_sel = sel; lib_sel_at = frame_no; }
  }
  if (away_seen != away_ver()) { rows_due = 1; rows_again(); }
  if (frow_seen_ver != frow_ver()) refilter_wanted = 1; // (a favourite added or taken off: the row again)
  const float at = floorf(scroll + 0.5f); // (everything on whole pixels, sharp at rest, and moved by the fraction left while it scrolls)
  sheet_over = sheet_up;
  GROUP_AS(scrolled, grp_with(0, at - scroll, 1, 0, 0, 1));
  {
    float y0 = TOP + LIB_PAD - at;
    if (frow_draw(y0) < 0) { in = saved_in; return; }
    float hy0 = y0 + (nfrow ? FROW_H : 0);
    int hn = lhero_draw(hy0, wanted, 16);
    if (hn < 0) { in = saved_in; return; }
    nw += hn;
    if (saved_head()) { // (the vault's own below)
      const float sy = hy0 + (nlhero ? LHERO_H : 0);
      if (sy + SAVED_H > TOP - 4 && sy < H) section_head(LIB_LX, sy + 21, "sec_heart", "Saved", nshown);
    }
  }
  LoopSeen seen[LOOP_SEEN + LOOP_NEXT]; int nseen = 0; // (the videos in sight)
  int better[64], nb = 0, finer = -1; // (cards whose picture isn't their size, after those with none; one to be made finer when all's still)
  static Spring choosing; // (0 to 1: many are being chosen, each with its circle)
  const float ch_t = spring(&choosing, selecting, 0.3f, 1, 0.004f);
  cards_begin(&lib_cards, lgrid.built, anew);
  for (int k = first; k < nshown && k < lgrid.n; k++) {
    int i = shown[k];
    Rect rc = lgrid.r[k];
    float x = rc.x, y = TOP + LIB_PAD + rc.y - at, cw = rc.w, ch = rc.h;
    if (book_shelf) { x += 7; y += 7; cw -= 14; ch -= 14; } // (the Comics shelf: room between the books)
    if (y > H) break;
    last = k + 1;
    if (y + ch < TOP - 4) continue;
    { float hw, hh; if (held_card(i, &hw, &hh)) { tfine[i] = 1; thumb_ask(i, hw, hh, wanted, &nw, 64); continue; } }
    LvItem *it = &vault.items[i];
    vita2d_texture *t = thumb_of(i);
    const int soon = t ? 0 : near_here(i, cw, ch); // (-1: decoded already, there in a frame or two: not asked for again)
    if (soon > 0) t = thumb_of(i);
    if (t && !flinging) { // (made for another size of card, or from a thumbnail smaller than this one)
      int w8 = thumb_wants(i, cw, ch);
      if (w8 == 2 && nb < 64) { want_size(i, cw, ch); better[nb++] = i; }
      else if (w8 == 3 && finer < 0) finer = i;
    }
    int on = k == sel && !in.touching && !lhero_on && !frow_on && !sheet_up; // (a sheet open: the ring is the sheet's)
    const int chosen = selecting && picked && picked[i];
    CardAt go;
    Card *card = card_here(&lib_cards, item_key(i), x, y, cw, ch, t ? tray_pic(&lib_tray, slot_of, i) : NULL, chosen, &go);
    // (its picture's in the full view, or on its way there or back: its place is empty)
    if (fly_card(&lfly, item_key(i), x + go.dx, y + go.dy, cw, ch)) { card->lift = (Spring){0, 0}; if (!t && !flinging && nw < 64) { want_size(i, cw, ch); wanted[nw++] = i; } continue; }
    // (the chosen one lifts a little, a soft shadow under it, and the one it was before settles back)
    const float lu = spring(&card->lift, on, 0.42f, 0.78f, 0.004f), grow = roundf(3 * cv_01(lu));
    // (under a finger, or ✕ held on it: pressed in; picked, with others: a little smaller, with a squeeze and a
    //  spring back; just saved: it pops in with a bounce)
    const float pk = spring(&card->pick, chosen, 0.4f, 0.42f, 0.004f);
    float sc = sink(key_of(11, i & 4095, 0), !sheet_up && ((in.touching && !in.moved && in.down_y > TOP && in.down_y < H - BAR && in.down_x >= x && in.down_x < x + cw && in.down_y >= y && in.down_y < y + ch) || (on && cross_down_at && (in.now & SCE_CTRL_CROSS)))) * (1 - 0.06f * pk);
    if (i == lib_pop_item && !lib_pop_at) lib_pop_at = now_at(); // (its bounce when it's first seen)
    const float pop = i == lib_pop_item ? run(lib_pop_at, 44) : 1;
    if (pop < 1) sc *= 1 + sinf(pop * 3.14159f * 2.5f) * (1 - pop) * (1 - pop) * 0.16f;
    GROUP(go.dx, go.dy - 3 * lu, go.sc * sc, x + cw / 2, y + ch / 2, go.a);
    if (lu > 0.01f) rrect_round(x - grow + 3, y - grow + 9, cw + 2 * grow - 6, ch + 2 * grow, 10, RGBA(0, 0, 0, (int)(110 * cv_01(lu))));
    if (pk > 0.01f) { // (an accent glow breathing around it; and just picked, a ring going out)
      const float br = 0.75f + 0.25f * wave(0.09f, k * 0.7f), rp = card->was_pick ? run(card->pick_at, 20) : 1, rr = 4 + cv_out2(rp) * 16;
      glow_box(x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 10, 16, with_alpha(ACC, (int)(cv_01(pk) * br * 130)));
      if (rp < 1) rrect_round(x - grow - rr, y - grow - rr, cw + 2 * grow + 2 * rr, ch + 2 * grow + 2 * rr, 10 + rr, with_alpha(ACC, (int)(90 * (1 - rp))));
    }
    if (on) { fr_x = x - 3; fr_y = y - 6; fr_w = cw + 6; fr_h = ch + 6; }
    // (in All a comic is a plain card like the rest: the book's look is the Comics shelf's)
    if (book_shelf) { // (the pages' edges behind it, a book's thickness)
      int bp = book_count[i];
      int pages = bp > 40 ? 4 : bp > 12 ? 3 : 2;
      for (int e = pages; e >= 1; e--) rrect(x - grow + e * 3, y - grow + e * 3, cw + 2 * grow, ch + 2 * grow, 6, e & 1 ? RGBA(238, 232, 224, 255) : RGBA(180, 172, 164, 255));
    }
    // (a video, or a GIF, that moves (loops.c): over its still, and once it's all to be seen without that)
    const int moves = (is_video(it) || is_gif(it)) && !is_locked(i);
    Loop *lp = moves ? loop_on(0, item_key(i), !cfg.oneprev || on) : NULL;
    if (moves && nseen < LOOP_SEEN && (!cfg.oneprev || on)) seen[nseen++] = (LoopSeen){item_key(i), i};
    // (the chosen one: its corners rounded to the outline's, so nothing of it shows outside the ring)
    if (t && lp && lp->a >= 1) {}
    else if (t) draw_cover_lift(t, x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, grow / 3, on, RGBA(255, 255, 255, 255));
    else {
      if (tstate[i] == 3) { rrect(x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 8, SURF); text_center(x + cw / 2, y + ch / 2, FAINT, 14, "No picture"); }
      else {
        // (still coming: a shimmering card with a small loading ring; the grid never waits for it)
        { unsigned tc; if (tint_get(it->id, &tc)) skeleton_c(x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 8, mix_col(SURF, RGBA(tc >> 16, (tc >> 8) & 255, tc & 255, 255), 0.8f)); else skeleton(x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 8); }
        spinner(x + cw / 2, y + ch / 2, 8);
        if (!flinging && nw < 64 && soon >= 0) { want_size(i, cw, ch); wanted[nw++] = i; }
      }
    }
    if (lp) loop_draw(lp, x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, grow / 3, on);
    if (is_video(it) || is_gif(it)) {
      char d[24];
      if (is_gif(it)) snprintf(d, sizeof d, "GIF");
      else if (it->duration > 0) snprintf(d, sizeof d, "%d:%02d", (int)it->duration / 60, (int)it->duration % 60);
      else snprintf(d, sizeof d, "\u25b6"); // (its length not known yet: just that it's a video)
      int tw = text_w(13, d);
      rrect(x + cw - tw - 16, y + ch - 26, tw + 12, 20, 10, RGBA(0, 0, 0, 150));
      text(x + cw - tw - 10, y + ch - 11, TEXT, 13, d);
    }
    if (book_shelf) { // (a book: its name across the foot, its pages in the corner)
      // a book's look: its spine at the left (a shade and a light line), and how far it's been read
      grad(x, y, 14, ch, RGBA(0, 0, 0, 255), 150, 0, 1);
      vita2d_draw_rectangle(x + 14, y + 4, 1, ch - 8, RGBA(255, 255, 255, 40));
      if (book_read && book_read[i] > 0 && book_count[i] > 0) { // (how far it's been read: a ring in its corner, the share inside)
        float f = fminf(1, book_read[i] / (float)book_count[i]);
        float rcx = x + cw - 22, rcy = y + ch - 66, rr = 14;
        circle(rcx, rcy, rr + 4, RGBA(0, 0, 0, 150));
        ring(rcx, rcy, rr, 1.75f, with_alpha(TEXT, 40));
        arc(rcx, rcy, rr, 1.75f, 0, f, ACC);
        char pc2[8]; if (f >= 1) snprintf(pc2, sizeof pc2, "\u2713"); else snprintf(pc2, sizeof pc2, "%d", (int)(f * 100));
        text_center((int)rcx, (int)rcy + 4, TEXT, f >= 1 ? 13 : 10, pc2);
      }
      if (book_new && book_new[i]) { // (a new chapter in it, not read yet: a ribbon across its corner)
        float rx = x + cw - 70, ry = y + 34;
        rrect_round(rx, ry, 66, 20, 10, ACC);
        sheen(rx, ry, 66, 20, 10, 0, 0.6f, 70);
        text_center((int)(rx + 33), (int)ry + 15, RGBA(20, 12, 16, 255), 11, "NEW");
      }
      grad(x, y + ch - 46, cw, 46, RGBA(0, 0, 0, 255), 0, 200, 0);
      text_fit((int)x + 8, (int)(y + ch - 10), TEXT, 14, it->collection, (int)cw - 16);
      { // (on the card: readable offline, a small glass badge)
        int bw = text_w(11, "Offline") + 30;
        rrect(x + 18, y + 7, bw, 20, 10, RGBA(0, 0, 0, 120));
        rrect(x + 18, y + 6, bw, 20, 10, with_alpha(mix_col(SURF2, ACC, 0.3f), 220));
        sheen(x + 18, y + 6, bw, 20, 10, 1, 0.6f, 44);
        icon("save", x + 30, y + 16, ACC);
        text(x + 40, y + 20, TEXT, 11, "Offline");
      }
      char pc[24];
      snprintf(pc, sizeof pc, "%d p", book_count[i]);
      int tw = text_w(13, pc);
      rrect(x + cw - tw - 16, y + 6, tw + 12, 20, 10, RGBA(0, 0, 0, 160));
      text(x + cw - tw - 10, y + 21, TEXT, 13, pc);
    }
    if (!book_shelf && is_cover_in_all(i)) { // (a comic in All: a plain card, a glass badge saying so, with its pages)
      char bl[32];
      snprintf(bl, sizeof bl, "Comic \u00b7 %d p", cover_pages[i]);
      int bw = text_w(11, bl) + 34;
      rrect(x + 8, y + 9, bw, 22, 11, RGBA(0, 0, 0, 120));
      rrect(x + 8, y + 8, bw, 22, 11, with_alpha(mix_col(SURF2, ACC, 0.35f), 225));
      sheen(x + 8, y + 8, bw, 22, 11, 1, 0.6f, 44);
      icon("book", x + 21, y + 19, ACC);
      text(x + 32, y + 23, TEXT, 11, bl);
    }
    if (lv_likes_of(&vault, it) > 0) { // (its hearts: how many times it's been appreciated)
      int nl = lv_likes_of(&vault, it);
      char nb[12]; snprintf(nb, sizeof nb, "%d", nl);
      rrect(x + 6, y + ch - 26, 24 + (nl > 1 ? text_w(11, nb) + 4 : 0), 20, 10, RGBA(0, 0, 0, 140));
      heart(x + 16, y + ch - 16, 6, ACC);
      if (nl > 1) text(x + 25, y + ch - 11, TEXT, 11, nb);
    }
    if (is_locked(i)) { // (above the level the slideshow session has reached)
      vita2d_draw_rectangle(x, y, cw, ch, RGBA(14, 10, 14, 225));
      rrect(x + cw / 2 - 7, y + ch / 2 - 10, 14, 12, 3, DIM);
      circle(x + cw / 2, y + ch / 2 - 10, 5, DIM);
      circle(x + cw / 2, y + ch / 2 - 10, 3, RGBA(14, 10, 14, 255));
      textf(x + cw / 2 - text_w(13, "Level 10") / 2, y + ch / 2 + 18, DIM, 13, "Level %d", it->nsfw);
    }
    if (!it->path) { rrect(x + 6, y + 6, 20, 20, 10, RGBA(0, 0, 0, 160)); text_center(x + 16, y + 21, ACC2, 14, "!"); }
    if (ch_t > 0.01f && pk < 0.95f) { // (its empty circle, growing in as choosing begins)
      GROUP(0, 0, cv_back(ch_t), x + cw - 16, y + 16, ch_t);
      circle(x + cw - 16, y + 16, 11, with_alpha(RGBA(255, 255, 255, 255), 150)); circle(x + cw - 16, y + 16, 9, RGBA(0, 0, 0, 110));
    }
    if (pk > 0.01f) { // (an accent wash and a rim on it, the check popping in with an overshoot)
      const float pa = cv_01(pk);
      rrect_round(x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 9, with_alpha(ACC, (int)(40 * pa)));
      ring9(x - grow - 2, y - grow - 2, cw + 2 * grow + 4, ch + 2 * grow + 4, with_alpha(ACC, (int)(230 * pa)));
      GROUP(0, 0, pk, x + cw - 16, y + 16, pa);
      circle(x + cw - 16, y + 16, 13, RGBA(255, 255, 255, 230));
      circle(x + cw - 16, y + 16, 11, ACC);
      text_center(x + cw - 16, y + 22, RGBA(20, 12, 16, 255), 14, "\u2713");
    }
    if (cfg.datediv && (cfg.sort == 0 || cfg.sort == 1) && !book_shelf) { // (where a day, week or month begins: a small label on its first card)
      char g1[32], g0[32] = "";
      date_group(it->added, g1, sizeof g1);
      if (k > 0) date_group(vault.items[shown[k - 1]].added, g0, sizeof g0);
      if (strcmp(g1, g0)) {
        int lw = text_w(13, g1) + 22;
        rrect_round(x + 6, y + ch - 30 - 22, lw, 24, 12, RGBA(0, 0, 0, 120));
        rrect_round(x + 5, y + ch - 32 - 22, lw, 24, 12, with_alpha(mix_col(SURF2, ACC, 0.35f), 235));
        sheen(x + 5, y + ch - 32 - 22, lw, 24, 12, 0, 0.6f, 42);
        text(x + 16, y + ch - 15 - 22, TEXT, 13, g1);
      }
    }
    if (pop < 1) ring9(x - 3, y - 3, cw + 6, ch + 6, with_alpha(ACC, (int)(200 * (1 - pop)))); // (and a pink ring)
    if (t && thumb_in(i) < 1) { unsigned tc, ph = tint_get(it->id, &tc) ? mix_col(SURF, RGBA(tc >> 16, (tc >> 8) & 255, tc & 255, 255), 0.8f) : SURF; vita2d_draw_rectangle(x, y, cw, ch, with_alpha(ph, (int)(255 * (1 - thumb_in(i))))); } // (its picture just come: fading up from the loading card)
    touch_film(key_of(11, i & 4095, 9), !sheet_up && touch_on(x, y, cw, ch) && in.down_y > TOP && in.down_y < H - BAR, x - grow, y - grow, cw + 2 * grow, ch + 2 * grow, 10);
    if (in.touching && in.tx >= x && in.tx < x + cw && in.ty >= y && in.ty < y + ch && lib_long_press_card(k)) { sel = k; }
    if (hit((int)x, (int)y, (int)cw, (int)ch) && in.tap_y > TOP && in.tap_y < (selecting ? H - BAR - 58 : H - BAR)) { // (choosing: not under its bar)
      sel = k;
      if (selecting) { picked[i] ^= 1; npicked += picked[i] ? 1 : -1; sfx_toggle(picked[i]); }
      else { lib_open(k); in = saved_in; return; }
    }
  }
  cards_end(&lib_cards);
  if (!flinging) { // (the chosen one first; and the ones further down, for later)
    for (int k = 1; k < nseen; k++) if (sel >= 0 && sel < nshown && seen[k].at == shown[sel]) { const LoopSeen s = seen[k]; memmove(seen + 1, seen, (size_t)k * sizeof *seen); seen[0] = s; }
    int nnext = 0;
    for (int k = last; k < nshown && k < last + 60 && nnext < LOOP_NEXT; k++) if ((is_video(&vault.items[shown[k]]) || is_gif(&vault.items[shown[k]])) && !is_locked(shown[k])) seen[nseen + nnext++] = (LoopSeen){item_key(shown[k]), shown[k]};
    loops_seen(0, seen, nseen, nnext, (float)ROW_H, (nw ? 0 : 2) | (!in.touching && fabsf(scroll_v) < 0.5f && !glide.on && !sheet_up && !selecting && !page_behind && screen == S_LIBRARY && lfly.phase == FLY_NONE && !nw));
  }
  if (fr_x >= -2) focus_ring(fr_x, fr_y, fr_w, fr_h);
  // (and the next screenful the way it's going, ready before it's needed: below going down, above
  //  going up)
  near_later = 1;
  if (!flinging) {
    for (int j = 0; j < nb && nw < 64; j++) wanted[nw++] = better[j];
    int up = scroll_v < -1 || in.ly < -0.2f || (in.touching && in.drag_dy > 2), ahead = tray_ahead(&lib_tray, 18);
    for (int j = 0; j < ahead; j++) {
      int k = up ? first - 1 - j : last + j;
      if (k < 0 || k >= nshown || k >= lgrid.n) break;
      thumb_ask(shown[k], lgrid.r[k].w, lgrid.r[k].h, wanted, &nw, 64);
    }
    // (all of them there and nothing moving: one whose thumbnail is smaller than its card, as those saved
    //  on the Vita by earlier versions are, made again from the picture itself, crisper; then the next)
    if (!nw && finer >= 0 && !in.touching && fabsf(scroll_v) < 0.5f && !glide.on && !eco_on && !sheet_up) { tfine[finer] = 1; wanted[nw++] = finer; }
    near_ask(first, last, up);
  }
  // (flung: where it'll stop is known from the start, the slowing being the same each frame: scroll +
  //  speed / (1 - 0.94). The cards there are asked for now, so they're ready as it lands, and none of
  //  the ones flown past are decoded for nothing)
  else if (!in.touching && scroll_v != 0) {
    float land = fminf(fmaxf(scroll + scroll_v / 0.06f, 0), max_scroll);
    const int k0 = grid_first(&lgrid, land - 8);
    int k = k0;
    for (; k < nshown && k < lgrid.n && nw < 64; k++) {
      if (TOP + LIB_PAD + lgrid.r[k].y - land > H) break;
      thumb_ask(shown[k], lgrid.r[k].w, lgrid.r[k].h, wanted, &nw, 64);
    }
    near_ask(k0, k, scroll_v < 0);
  }
  near_later = 0;
  if (!nw && scroll < 2 && !scroll_v && cat == -1 && !query[0] && !smart && !selecting && !book_inside && every(60)) first_note();
  if (library_asks()) ask_thumbs(wanted, nw); // (flung: the ones where it'll stop; the ones asked for before are let go)
  PT("lib: grid");
  // (nothing to show: no saved ones, and no favourites in a row above either; with favourites there,
  //  the row is what's shown, not "empty" over it)
  if (!nshown && !nfrow && !nlhero) {
    if (cfg.lmode == 3 && !query[0]) {
      empty_mark("big_book", W / 2, TOP + 80, ACC);
      text_center(W / 2, TOP + 150, DIM, 20, "No comics yet");
      text_center(W / 2, TOP + 180, FAINT, 16, "Save a chapter from the Comics tab, or give a collection the category Comics");
    } else if ((cfg.lmode == 2 || cfg.lmode == 4) && vault.n > 0 && !query[0]) {
      empty_mark("big_tray", W / 2, TOP + 80, ACC);
      title_center(W / 2, TOP + 150, TEXT, 22, cfg.lmode == 2 ? "No clips yet" : "No episodes yet");
      text_center(W / 2, TOP + 180, FAINT, 16, cfg.lmode == 2 ? "Short videos you save from the Browser's Clips land here"
                                                               : "Videos ten minutes or longer, from the Browser's Episodes, land here");
    } else if (vault.n == 0 && !query[0]) {
      // (a new vault: where things come from, one of the girls standing by it, still)
      decor_draw(DEC_TEARJU, W - 150, H - 70, 300, -150); // (a negative alpha: still, no breathing, bobbing or bounce)
      empty_mark("big_tray", W / 2, TOP + 70, ACC);
      title_center(W / 2, TOP + 140, TEXT, 24, "Your vault is empty");
      text_center(W / 2, TOP + 172, DIM, 16, "Find pictures and videos in the Browser and save them here,");
      text_center(W / 2, TOP + 196, DIM, 16, "or save comics from the Comics tab.");
    } else { // (only here: the cases above say their own, not this over them)
      decor_draw(query[0] ? DEC_CROPTOP : DEC_SONICO, W - 140, H - BAR + 6, 260, -255); // (still, as above)
      empty_mark(query[0] ? "big_search" : "big_tray", W / 2, TOP + 80, ACC);
      text_center(W / 2, TOP + 150, DIM, 20, query[0] ? "Nothing matches that search" : "Nothing here");
      if (query[0]) text_center(W / 2, TOP + 180, FAINT, 16, "Tap Library below to see everything again");
    }
  }
  away_ask();
  PT("lib: empty+bar");
  if (wfly.phase == FLY_HOME) web_fly_draw();
  lib_fly_draw(); // (a picture on its way home from the full view: over the cards, under the header and the bar, which come in as it goes)
  // --- the top: one row of large buttons (tucked away while scrolling down) ---
  grp_back_to(&scrolled);
  { const float hu = lfly.phase == FLY_HOME ? cv_out2(run(lfly.at, 16)) : wfly.phase == FLY_HOME ? cv_out2(run(wfly.at, 16)) : 1; grp_push(grp_with(0, -30 * (1 - hu), 1, 0, 0, hu)); }
  int hy = HDR_Y;
  vita2d_draw_rectangle(0, hy, W, TOP_FULL, with_alpha(BG, 250));
  int sx = W - 12;
  int title_end;
  int cat_at = -1;
  if (book_inside) { // (in a book: back to the shelf, and its name)
    rrect(10, hy + 9, 56, LB_H, LB_H / 2.0f, SURF2);
    icon_sc("back", 38, LB_C, 1.3f, TEXT);
    if (hit(10, hy + 4, 56, 61)) { sfx(SFX_BACK); close_book(); in = saved_in; in.pressed = 0; in.tap = 0; draw_bar(); return; }
    title_end = 78;
  } else {
    title_end = 10 + draw_modes(10, hy + 9) + 10;
    // the category: one button, its list opening under it
    cat_at = title_end; // (drawn once the right side is laid out: always CAT_W wide)
  }
  // (fixed sizes, so the row never moves: whatever the sort, the category's name or the filters, each
  //  button keeps its width and place, a long name cut short with an ellipsis; the small buttons share
  //  the gap between the two sides evenly)
  enum { CAT_W = 148, SORT_W = 132, FILT_W = 112 };
  int nf = (cfg.kind != 0) + (lf.nsfw_max != 0) + (lf.stars_min != 0) + (lf.album != 0) + (lf.coll[0] != 0 && !book_inside);
  int hb;
  sx -= stats_corner() + 2; // (Your stats, in the corner)
  // (the favourites, kept as links: a row of their own at the top of the page, "Favorited")
  if (!book_inside) {
    sx -= head_button_w(sx, "sort", SORTS[cfg.sort], SURF2, SORT_W, &hb) + 8;
    if (hb) { sfx(SFX_OPEN); lsheet = LS_SORT; lsheet_sel = cfg.sort; }
    // (△: choosing starts, with the one the cursor is on picked)
    else if (!selecting && (in.pressed & SCE_CTRL_TRIANGLE) && nshown && sel >= 0 && sel < nshown) {
      if (pick_start(shown[sel])) sfx(SFX_SELECT);
      in.pressed &= ~SCE_CTRL_TRIANGLE;
    }
  }
  sx -= head_button_w(sx, "sliders", "Filters", nf ? with_alpha(ACC, 110) : SURF2, FILT_W, &hb) + 8;
  if (nf) { // (how many are on: a small badge on its icon, not in its name, so it stays the same width)
    char nb[8]; snprintf(nb, sizeof nb, "%d", nf);
    float bx = sx + 8 + 36, by = HDR_Y + 17;
    static int was; static unsigned was_at; // (another one on, or off: it pops)
    if (nf != was) { was = nf; was_at = now_at(); }
    GROUP(0, 0, pop_sc_at(was_at), bx, by, 1);
    circle(bx, by + 1, 10, RGBA(0, 0, 0, 90));
    circle(bx, by, 10, ACC);
    text_center((int)bx, (int)by + 5, RGBA(20, 12, 16, 255), 12, nb);
  }
  if (hb || (!selecting && (in.pressed & SCE_CTRL_SQUARE))) { sfx(SFX_OPEN); head_pop("sliders"); lsheet = LS_FILTERS; lsheet_sel = 0; }
  if (cat_at >= 0) { // the category: one button, always CAT_W wide, its list opening under it
    char cl[80];
    snprintf(cl, sizeof cl, "%s", smart ? SMART[smart - 1] : cat < 0 ? "Categories" : vault.cats[cat]);
    int cw = CAT_W;
    GROUP(0, 0, sink(key_of(1, cat_at, cw), in.touching && !in.moved && in.down_y < hy + 65 && in.down_x >= cat_at && in.down_x < cat_at + cw), cat_at + cw / 2.0f, LB_C, 1);
    rrect(cat_at, hy + 9, cw, LB_H, LB_H / 2.0f, cat < 0 && !smart ? SURF2 : with_alpha(ACC, 110));
    text_fit(cat_at + 16, hy + 40.5f, TEXT, 17, cl, cw - 40);
    { // (its arrow turns down while the list is open)
      const float open = follow_from(key_of(13, 1, 1), 0, lsheet == LS_CATS, 0.35f);
      static int mark = -2; if (mark == -2) mark = icon_find("chev_r");
      icon_turned(mark, cat_at + cw - 18, LB_C, open * 1.5708f, DIM);
    }
    if (hit(cat_at, hy + 4, cw, 61)) cats_open();
    title_end = cat_at + cw + 10;
  }
  // (the count, small, just after the category; in a book, the book's name and its pages)
  char info[200];
  if (book_inside) snprintf(info, sizeof info, "%s · %d pages", lf.coll, nshown);
  else snprintf(info, sizeof info, "%d", nshown);
  int info_w = book_inside ? 0 : text_w(14, info);
  if (!book_inside) snprintf(info, sizeof info, "%d", (int)roundf(follow(key_of(12, 1, 1), nshown))); // (it counts up or down to it)
  // (between the two sides: a search, the bin, the card size, the connection, and the clear-filters ✕,
  //  spread evenly over the gap, the same room between each and at both ends; in a book, kept to the
  //  right, the book's name using what's left)
  enum { MI_QUERY, MI_BIN, MI_GRID, MI_WIFI, MI_CLEAR, MI_N };
  int gap_l = title_end + info_w, gap_r = sx + 8; // (from the count to Filters' edge)
  // (as large as there's room for: a little smaller with the ✕ beside them)
  const float dw = follow(key_of(12, 2, 1), fmaxf(34, fminf(INSET_D, (gap_r - gap_l - 5 * (nf ? 5 : 4)) / (nf ? 4.0f : 3))));
  const int d = (int)(dw + 0.5f);
  int mw[MI_N] = {0, d, d, d, nf ? d : 0};
  {
    int room = gap_r - gap_l - 3 * d - mw[MI_CLEAR];
    if (query[0] && room > 120) mw[MI_QUERY] = room - 60 < 150 ? room - 60 : 150;
  }
  int mx[MI_N], n_on = 0, tot = 0;
  for (int k = 0; k < MI_N; k++) if (mw[k]) { n_on++; tot += mw[k]; }
  {
    float g = book_inside ? 8 : (gap_r - gap_l - tot) / (float)(n_on + 1);
    if (g < 3) g = 3;
    float x = book_inside ? gap_r - tot - g * n_on : gap_l + g;
    for (int k = 0; k < MI_N; k++) if (mw[k]) { mx[k] = (int)roundf(x); x += mw[k] + g; }
    if (book_inside) gap_r = mx[MI_BIN] - 8;
  }
  if (mw[MI_QUERY]) {
    char q[160];
    snprintf(q, sizeof q, "“%.12s%s”", query, strlen(query) > 12 ? "…" : "");
    head_button_w(mx[MI_QUERY] + mw[MI_QUERY], "xmark", q, with_alpha(ACC, 80), mw[MI_QUERY], &hb);
    if (hb) { query[0] = 0; refilter(); }
  }
  online_inset(mx[MI_WIFI] + dw / 2, dw); // (the connection: a small pressed-in button, green or red)
  // (the card size: the same pressed-in look, a grid; a tap goes round the three sizes, the button popping)
  if (size_button(mx[MI_GRID] + dw / 2, dw) && !book_shelf) resize_to((lf.size + 1) % 3, mx[MI_GRID] + dw / 2, LB_C);
  if (nf) { // (one tap clears them all)
    const float cx2 = mx[MI_CLEAR] + dw / 2;
    circle(cx2, LB_C, dw / 2, with_alpha(ACC, 80));
    icon_sc("xmark", cx2, LB_C, 1.2f * dw / INSET_D, TEXT);
    if (hit(mx[MI_CLEAR], hy + 5, d, 59)) { sfx(SFX_CLOSE); cfg.kind = 0; lf.nsfw_max = 0; lf.stars_min = 0; lf.album = 0; if (!book_inside) lf.coll[0] = 0; refilter(); say("Filters cleared"); }
  }
  if (book_inside) title_fit(title_end, hy + 42, TEXT, 21, info, gap_r - title_end - 4);
  else text(title_end, hy + 39.5f, FAINT, 14, info);
  { // (Clean up: a bin, the same pressed-in look; pressed, it pops before Clean up opens)
    static unsigned bin_go;
    if (inset_button(2, "trash", mx[MI_BIN] + dw / 2, dw, 29.5f, ACC) && !book_inside && !bin_go) { pop_hit(2); sfx(SFX_TICK); bin_go = frame_no + 9; }
    if (bin_go && (int)(frame_no - bin_go) > 20) bin_go = 0; // (left before it opened)
    if (bin_go && (int)(frame_no - bin_go) >= 0) { bin_go = 0; sfx(SFX_OPEN); clean_open(); in = saved_in; in.pressed = 0; in.tap = 0; return; }
  }
  if (!book_inside) mode_name(10, hy + 9);
  PT("lib: header");
  // the modes: L / R (in a book: back to the shelf first)
  if (in.pressed & (SCE_CTRL_RTRIGGER | SCE_CTRL_LTRIGGER)) {
    if (book_inside) close_book();
    set_mode(mode_step((in.pressed & SCE_CTRL_RTRIGGER) ? 1 : -1));
  }

  { // (the bar for the chosen ones: up from the tab bar as choosing begins, and back when it's done)
    const float up = ch_t;
    static int said;
    if (selecting) said = npicked;
    if (up > 0.004f) {
    // choosing many: ✕ (or a tap) picks, △ what to do with them, ○ done
    // (a bar of its own: how many, and buttons a finger can reach: Delete, Actions, Done)
    char t[80];
    foot_is(46);
    snprintf(t, sizeof t, "%d chosen", said);
    GROUP(0, (1 - up) * 46, 0.94f + 0.06f * up, W / 2, H - BAR - 30, up);
    int bw = 96, bh = 34, gap = 8, tw = text_w(15, t) + 24, w = tw + 3 * (bw + gap) + 8, bx = W / 2 - w / 2, by = H - BAR - 50;
    rrect(bx, by - 4, w, bh + 8, 21, with_alpha(SURF2, 245));
    text(bx + 14, by + 23, TEXT, 15, t);
    const char *lab[3] = {"Delete", "Actions", "Done"};
    for (int b = 0; b < 3; b++) {
      int x = bx + tw + b * (bw + gap);
      int on = b == 0 ? said > 0 : b == 1 ? said > 0 : 1;
      GROUP(0, 0, sink(key_of(1, x, by), selecting && in.touching && !in.moved && in.down_x >= x && in.down_x < x + bw && in.down_y >= by - 4 && in.down_y < by + bh + 4), x + bw / 2.0f, by + bh / 2.0f, 1);
      rrect(x, by, bw, bh, 17, b == 0 ? with_alpha(RGBA(220, 70, 80, 255), on ? 255 : 90) : b == 1 ? with_alpha(ACC, on ? 255 : 90) : SURF);
      text_center(x + bw / 2, by + 23, b == 2 ? TEXT : RGBA(20, 12, 16, 255), 15, lab[b]);
      if (selecting && on && hit(x, by, bw, bh)) {
        if (b == 0) { delete_picked(); return; } // (deleted at once, for good)
        else if (b == 1) { sfx(SFX_OPEN); lsheet = LS_BATCH; lsheet_sel = 0; delete_armed = 0; }
        else in.pressed |= SCE_CTRL_CIRCLE;
        in.tap = 0; open_now = 0;
      }
    }
    text_center(W / 2, by - 12, FAINT, 12, "\u2715 or tap: pick  \u00b7  \u25b3 actions  \u00b7  \u25cb done");
    }
  }
  if (selecting) {
    if (open_now && nshown) { int i = shown[sel]; picked[i] ^= 1; npicked += picked[i] ? 1 : -1; sfx_toggle(picked[i]); }
    if ((in.pressed & SCE_CTRL_TRIANGLE) && npicked) { sfx(SFX_OPEN); lsheet = LS_BATCH; lsheet_sel = 0; delete_armed = 0; }
    if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); selecting = 0; picks_clear(); in.pressed &= ~SCE_CTRL_CIRCLE; }
  } else {
    if (open_now && nshown) lib_open(sel);
    if ((in.pressed & SCE_CTRL_START) && nshown && !book_shelf) {
      int k = show_pool_on(sel < nshown ? shown[sel] : -1); // (the slideshow's own list: pictures, GIFs, short clips)
      if (nshown) { sfx(SFX_SLIDESHOW); open_viewer(k, 1); } else { show_pool = 0; refilter(); sfx_nope(); say("No pictures, GIFs or short clips to show"); }
    }
    if ((in.pressed & SCE_CTRL_CIRCLE) && book_inside) { sfx(SFX_BACK); close_book(); }
    else if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_TAB); screen = S_WEB; } // (○ goes round the tabs: Library, Browser, Settings)
    // (a sideways swipe across the grid changes nothing: the category is chosen at the top)
  }
  draw_side_tab();
  draw_bar();
  in = saved_in;
  // (a sheet opened this frame doesn't also take the press that opened it: □ would close it again)
  if (!sheet_up) { in.pressed = 0; in.tap = 0; in.dbl = 0; }
  if (lsheet == LS_FILTERS) draw_filters_sheet();
  else if (lsheet == LS_BATCH) draw_batch_sheet();
  else if (lsheet == LS_CATS) draw_cats_sheet();
  else if (lsheet == LS_SORT) draw_sort_sheet();
  else if (lsheet == LS_COLLS) draw_colls_sheet();
  held_draw(scroll);
  if (screen != S_LIBRARY) return;
  draw_side();
}
