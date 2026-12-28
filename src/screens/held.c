// A card held in the Library: it lifts out of the grid, bigger, over a panel with all there is to do to it. A video
// plays there from its start, a GIF moves.
// (part of main.c's one translation unit: #included there, in order; see main.c)
enum { HE_STARS, HE_LEVEL, HE_CAT, HE_OPEN, HE_HEART, HE_SELECT, HE_TAGS, HE_DELETE, HE_N };
enum { HE_W = 760, HE_H = 200, HE_X = (W - HE_W) / 2, HE_Y = H - HE_H - 10, HE_TOP = 14, HE_ROOM = HE_Y - HE_TOP - 16 };
static struct { Spring up; int item, on, plays; unsigned at, heart; float w, h; } held;
static int held_card(int i, float *w, float *h) { // (its place in the grid is empty meanwhile; the picture it wants there: that size)
  if (held.up.x <= 0.004f || i != held.item) return 0;
  *w = held.w; *h = held.h;
  return 1;
}
static void held_stop(void) { if (held.plays) { stop_video(); held.plays = 0; } }
static void held_play(const LvItem *it) { // (once it's come up: opening one takes the memory card's time)
  char clip[800];
  const int can = is_video(it) && it->path, has_clip = lv_clip_name(&vault, it, clip, sizeof clip);
  held.plays = 1;
  if (can || has_clip) video_open_async(can ? it->path : NULL, has_clip ? clip : NULL, vc_loops(1));
  else vopen_fail_gen = vopen_gen; // (a GIF plays its own file)
}
static vita2d_texture *held_frame(const LvItem *it) {
  if (!held.plays) return NULL;
  if (vopen_ready && !vopen_ready_web && !vid) {
    pthread_mutex_lock(&cmx);
    if (vopen_ready && !vopen_ready_web && vopen_ready_gen == vopen_gen) {
      vid = vopen_ready; vid_clip = vopen_ready_clip; vopen_ready = NULL;
      vid_item = -1; // (a look at it: where it was left stays as it was)
      lv_video_set_volume(vid, cfg.volume * 32768 / 100);
    }
    pthread_mutex_unlock(&cmx);
  }
  if (vid) { vita2d_texture *t = lv_video_frame(vid); return t && lv_video_width(vid) > 0 && lv_video_height(vid) > 0 ? t : NULL; }
  if (is_gif(it) && !vopen_ready && flag_get(vopen_fail_gen) == vopen_gen) { vgif_run(it); return gif_play_frame(vgif); }
  return NULL;
}
static int held_press(float x, float y, float w, float h) { return in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y && in.down_y < y + h; }
// (one of its boxes, where the D-pad is lit; how far it's pressed in: for a GROUP of its own)
static void held_box(int k, int sel_, float x, float y, float w, float h, unsigned c) {
  const float lit = touch_mode ? 0 : on_off(key_of(77, k, 1), k == sel_);
  rrect_round(x, y, w, h, 18, mix_col(SURF2, c, 0.16f * lit));
  sheen(x, y, w, h, 18, 1, 0.4f, 16);
  if (lit > 0.5f) focus_ring_round(x, y, w, h, 18);
}
static void held_draw(float page) { // (page: how far the grid is scrolled)
  const int open = lsheet == LS_QUICK && quick_item >= 0 && quick_item < vault.n;
  if (open && (!held.on || held.item != quick_item)) { held_stop(); held.on = 1; held.item = quick_item; held.at = now_at(); held.heart = 0; lsheet_sel = HE_OPEN; }
  if (!open) { if (lsheet == LS_QUICK) lsheet = LS_NONE; if (held.on) { held.on = 0; held_stop(); } }
  const float t = spring(&held.up, open, open ? 0.25f : 0.34f, open ? 0.76f : 1, 0.003f), tt = cv_01(t);
  if (t <= 0 && !open) return;
  const int i = held.item;
  if (i < 0 || i >= vault.n) { held.up = (Spring){0, 0}; return; }
  const LvItem *it = &vault.items[i];
  popup_dim(SIDE_DIM, tt);
  if (open && !held.plays && (is_video(it) || is_gif(it)) && now_at() - held.at > 9) held_play(it);
  // --- the card, out of its place in the grid ---
  vita2d_texture *film = open ? held_frame(it) : NULL, *still = thumb_of(i);
  float asp = it->width > 0 && it->height > 0 ? it->width / (float)it->height : still ? vita2d_texture_get_width(still) / (float)vita2d_texture_get_height(still) : 0.75f;
  if (film && vid) asp = lv_video_width(vid) / (float)lv_video_height(vid);
  asp = fminf(2.3f, fmaxf(0.5f, asp));
  const float to = fminf(HE_W, HE_ROOM * asp), wide = roundf(follow_from(key_of(77, 20, 1), held.at == now_at() ? to : to, to, 0.3f)), high = fminf(HE_ROOM, roundf(wide / asp));
  held.w = wide; held.h = high;
  Rect from = {W / 2.0f - wide * 0.4f, HE_TOP + HE_ROOM * 0.1f, wide * 0.8f, high * 0.8f};
  for (int k = 0; k < nshown && k < lgrid.n; k++) if (shown[k] == i) { from = lgrid.r[k]; from.y += TOP + LIB_PAD - page; break; }
  const float x = cv_mix(from.x, W / 2.0f - wide / 2, t), y = cv_mix(from.y, HE_TOP + (HE_ROOM - high) / 2, t), w = cv_mix(from.w, wide, t), h = cv_mix(from.h, high, t);
  {
    SOFT(t != 1);
    glow_box(x, y + 8, w, h, 18, 26, RGBA(0, 0, 0, (int)(170 * tt)));
    if (still) draw_cover_round(still, x, y, w, h, 12, 0xFFFFFFFFu); else skeleton(x, y, w, h, 14);
    static float seen_; static unsigned of; // (its film, coming up over its still)
    if (of != held.at) { of = held.at; seen_ = 0; }
    if (film) {
      glide(&seen_, 1, 0.16f, 0.01f);
      if (vid) { cover_src_w = lv_video_width(vid); cover_src_h = lv_video_height(vid); }
      draw_cover_round(film, x, y, w, h, 12, RGBA(255, 255, 255, (int)(255 * cv_01(seen_))));
      cover_src_w = cover_src_h = 0;
      live();
    }
    ring_r(x - 2, y - 2, w + 4, h + 4, 17, 2, with_alpha(ACC, (int)(230 * tt)));
    if (film && vid && lv_video_duration(vid) > 0) { // (how far it is: a thin line at its foot)
      const float f = fminf(1, lv_video_pos(vid) / (float)lv_video_duration(vid));
      rrect(x + 14, y + h - 12, w - 28, 4, 2, RGBA(255, 255, 255, 70));
      rrect(x + 14, y + h - 12, fmaxf(4, (w - 28) * f), 4, 2, ACC);
    }
    if (open && held.plays && !film && now_at() - held.at > 40) spinner(x + w - 24, y + h - 24, 9);
    const float hu = held.heart ? run(held.heart, 46) : 1;
    if (hu < 1) heart(x + w / 2, y + h / 2 - 12 * cv_in2(hu), 34 * cv_back(cv_part(hu, 0, 0.4f)), with_alpha(ACC, (int)(235 * (1 - cv_in2(cv_part(hu, 0.5f, 1))))));
  }
  // --- the panel, up from under it ---
  int act = -1, d = 0;
  const int s = lsheet_sel;
  {
    GROUP(0, (1 - t) * 70, 0.94f + 0.06f * t, W / 2, H, tt);
    rrect_round(HE_X - 1, HE_Y + 4, HE_W + 2, HE_H, 28, RGBA(0, 0, 0, 110));
    rrect_round(HE_X, HE_Y, HE_W, HE_H, 28, with_alpha(SURF, 250));
    sheen(HE_X, HE_Y, HE_W, HE_H, 28, 1, 0.3f, 14);
    char what[120];
    if (is_video(it)) snprintf(what, sizeof what, "Video  \u00b7  %d:%02d", (int)it->duration / 60, (int)it->duration % 60);
    else snprintf(what, sizeof what, "%s  \u00b7  %d \u00d7 %d", is_gif(it) ? "GIF" : "Picture", it->width, it->height);
    char nm[160]; snprintf(nm, sizeof nm, "%.150s", it->name[0] ? it->name : it->file); lv_utf8_whole(nm); // (a name may have a line break in it)
    for (char *c = nm; *c; c++) if ((unsigned char)*c < 32) *c = ' ';
    title_fit(HE_X + 24, HE_Y + 31, TEXT, 19, nm, HE_W - 72 - text_w(14, what));
    text(HE_X + HE_W - 24 - text_w(14, what), HE_Y + 30, DIM, 14, what);
    const float ya = HE_Y + 46, ha = 62, yb = ya + ha + 10, hb = 68, x0 = HE_X + 12, wa[3] = {184, 336, 192};
    float cx = x0;
#define HELD_IN(k) const float in_##k = open ? cv_out3(run(held.at + 3 + (k) * 2, 16)) : 1; GROUP(0, 22 * (1 - in_##k), 1, 0, 0, in_##k)
    { // (its stars: each its own to tap)
      HELD_IN(0);
      held_box(HE_STARS, s, cx, ya, wa[0], ha, ACC);
      static int last_ = -1, whose = -1; static unsigned pop;
      if (whose == i && last_ != it->quality) pop = now_at();
      whose = i; last_ = it->quality;
      for (int k = 1; k <= 3; k++) {
        const float sx = cx + 38 + (k - 1) * 54, p = run(pop + (k - 1) * 4, 26), lit = on_off(key_of(77, 30, k), it->quality >= k);
        GROUP(0, -7 * cv_bump(p) * (1 - p), (1 + 0.3f * cv_bump(p) * (1 - p)) * sink(key_of(77, 31, k), held_press(sx - 27, ya, 54, ha)), sx, ya + ha / 2, 1);
        text_center((int)sx, (int)(ya + 43), mix_col4(with_alpha(TEXT, 50), ACC, lit), 34, "\u2605");
        if (hit((int)sx - 27, (int)ya, 54, (int)ha)) { lsheet_sel = HE_STARS; sfx(SFX_TOGGLE); set_int(i, "quality", k); }
      }
    }
    cx += wa[0] + 12;
    { // (its level: a step at either end, or right on the dots)
      HELD_IN(1);
      held_box(HE_LEVEL, s, cx, ya, wa[1], ha, ACC);
      for (int e = 0; e < 2; e++) {
        const float bx = e ? cx + wa[1] - 31 : cx + 31;
        GROUP(0, 0, sink(key_of(77, 32, e), held_press(bx - 31, ya, 62, ha)), bx, ya + ha / 2, 1);
        circle(bx, ya + ha / 2, 20, with_alpha(ACC, 60));
        rrect(bx - 8, ya + ha / 2 - 1.5f, 16, 3, 1.5f, ACC);
        if (e) rrect(bx - 1.5f, ya + ha / 2 - 8, 3, 16, 1.5f, ACC);
        if (hit((int)bx - 31, (int)ya, 62, (int)ha)) { lsheet_sel = HE_LEVEL; d = e ? 1 : -1; }
      }
      const float at = follow_from(key_of(77, 33, i), it->nsfw, it->nsfw, 0.3f), l0 = cx + 74, step = (wa[1] - 148) / 9;
      SOFT(at != it->nsfw);
      for (int k = 1; k <= 10; k++) circle(l0 + (k - 1) * step, ya + 42, 5 + 3.5f * fmaxf(0, 1 - fabsf(at - k)), mix_col4(with_alpha(TEXT, 50), ACC, cv_01(at - k + 1)));
      char b[16]; snprintf(b, sizeof b, "Level %d", it->nsfw);
      roll_text(key_of(77, 34, 1), cx + wa[1] / 2, ya + 25, TEXT, 15, b, 0.5f);
      if (in.touching && !in.moved && in.down_y >= ya && in.down_y < ya + ha && in.tx > l0 - 10 && in.tx < l0 + 9 * step + 10 && in.down_x > cx + 62 && in.down_x < cx + wa[1] - 62) {
        const int l = 1 + (int)((in.tx - l0) / step + 0.5f), to_ = l < 1 ? 1 : l > 10 ? 10 : l;
        if (to_ != it->nsfw) { lsheet_sel = HE_LEVEL; sfx(SFX_TICK); set_int(i, "nsfw", to_); }
      }
    }
    cx += wa[1] + 12;
    { // (its category, one after the other)
      HELD_IN(2);
      held_box(HE_CAT, s, cx, ya, wa[2], ha, ACC);
      text_center((int)(cx + wa[2] / 2), (int)ya + 23, DIM, 12, "Category");
      { char c[96]; snprintf(c, sizeof c, "%s", it->category ? it->category : ""); while (text_w(17, c) > wa[2] - 74 && c[0]) { c[strlen(c) - 1] = 0; lv_utf8_whole(c); } roll_text(key_of(77, 35, 1), cx + wa[2] / 2, ya + 46, TEXT, 17, c, 0.5f); }
      icon("chev_l", cx + 20, ya + ha / 2, ACC); icon("chev_r", cx + wa[2] - 20, ya + ha / 2, ACC);
      if (hit((int)cx, (int)ya, (int)wa[2] / 2, (int)ha)) { lsheet_sel = HE_CAT; d = -1; }
      if (hit((int)(cx + wa[2] / 2), (int)ya, (int)wa[2] / 2, (int)ha)) { lsheet_sel = HE_CAT; d = 1; }
    }
    static const char *const IC[] = {"play_fill", "heart_fill", "check", "tag", "trash"}, *const NM[] = {"Open", "Heart", "Select", "Tags", "Delete"};
    const float bw = (HE_W - 24 - 4 * 10) / 5.0f;
    for (int k = 0; k < 5; k++) {
      const float in_b = open ? cv_out3(run(held.at + 9 + k * 2, 16)) : 1;
      GROUP(0, 22 * (1 - in_b), 1, 0, 0, in_b);
      const float bx = x0 + k * (bw + 10), hot = k == 4 ? 1 : 0;
      const unsigned c = hot > 0 ? RGBA(235, 92, 104, 255) : ACC;
      GROUP(0, 0, sink(key_of(77, 36, k), held_press(bx, yb, bw, hb)), bx + bw / 2, yb + hb / 2, 1);
      held_box(HE_OPEN + k, s, bx, yb, bw, hb, c);
      icon_pop(k == 0 && !is_video(it) ? "image" : IC[k], bx + bw / 2, yb + 25, k == 1 && held.heart ? pop_sc_at(held.heart) : 1, c);
      char nb[40]; const int nl = k == 1 ? lv_likes_of(&vault, it) : 0;
      if (nl) snprintf(nb, sizeof nb, "Heart  %d", nl); else snprintf(nb, sizeof nb, "%s", NM[k]);
      text_center((int)(bx + bw / 2), (int)yb + 56, TEXT, 15, nb);
      if (hit((int)bx, (int)yb, (int)bw, (int)hb)) { lsheet_sel = HE_OPEN + k; act = HE_OPEN + k; }
    }
#undef HELD_IN
  }
  if (!open) return;
  // --- the buttons: ←→ along a row, ↑↓ between the two, ✕ does it (a value: one more), L / R one less or more ---
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_LEFT) lsheet_sel = lsheet_sel == HE_STARS ? HE_CAT : lsheet_sel == HE_OPEN ? HE_DELETE : lsheet_sel - 1;
  if (in.pressed & SCE_CTRL_RIGHT) lsheet_sel = lsheet_sel == HE_CAT ? HE_STARS : lsheet_sel == HE_DELETE ? HE_OPEN : lsheet_sel + 1;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) lsheet_sel = lsheet_sel <= HE_CAT ? (lsheet_sel == HE_STARS ? HE_OPEN : lsheet_sel == HE_LEVEL ? HE_SELECT : HE_DELETE) : lsheet_sel <= HE_HEART ? HE_STARS : lsheet_sel == HE_DELETE ? HE_CAT : HE_LEVEL;
  if (in.pressed & SCE_CTRL_LTRIGGER) d = -1;
  if (in.pressed & SCE_CTRL_RTRIGGER) d = 1;
  if (in.pressed & SCE_CTRL_CROSS) { if (lsheet_sel <= HE_CAT) d = 2; else act = lsheet_sel; }
  if (d && lsheet_sel == HE_STARS) { int q = it->quality + (d > 0 ? 1 : -1); if (d == 2 && q > 3) q = 1; sfx(SFX_TOGGLE); set_int(i, "quality", q < 1 ? 1 : q > 3 ? 3 : q); }
  if (d && lsheet_sel == HE_LEVEL) { int l = it->nsfw + (d > 0 ? 1 : -1); if (d == 2 && l > 10) l = 1; sfx(SFX_TICK); set_int(i, "nsfw", l < 1 ? 1 : l > 10 ? 10 : l); }
  if (d && lsheet_sel == HE_CAT) { sfx(SFX_TOGGLE); set_category(i, d > 0 ? 1 : -1); }
  if (act == HE_HEART) { char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); views_save_async(); held.heart = now_at(); sfx(SFX_DONE); }
  if (act == HE_TAGS && !ime_open) item_tags_ask(i);
  const int out = in.tap && act < 0 && in.tap_y < HE_Y && !(in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h);
  const int on_card_ = in.tap && act < 0 && !out && in.tap_y < HE_Y;
  if (act == HE_OPEN || on_card_) {
    int k = -1;
    for (int j = 0; j < nshown; j++) if (shown[j] == i) k = j;
    lsheet = LS_NONE; held.on = 0; held_stop(); held.up = (Spring){0, 0};
    save_edits_now();
    if (k >= 0) { sfx(SFX_SELECT); lib_open(k); }
  } else if (act == HE_SELECT) { lsheet = LS_NONE; save_edits_now(); if (pick_start(i)) sfx(SFX_SELECT); }
  else if (act == HE_DELETE) { lsheet = LS_NONE; held.on = 0; held_stop(); held.up = (Spring){0, 0}; save_edits_now(); delete_item(i); }
  else if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || out) { sheet_close(); if (vault.index_dirty) lib_after_change(); }
  in.pressed = 0; in.tap = 0; in.dbl = 0;
}
