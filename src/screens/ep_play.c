// Play, asked for on a card or the banner: a small window over the page looks for the episode on the sources, and grows
// into the player once it's found. The page itself stays where it is.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#define SQ_W 600
#define SQ_H 372
#define SQ_PW 352 // (the picture: the card's own)
#define SQ_PH 198
static struct { int ep, btn, was; unsigned at, found, failed; Rect pic; vita2d_texture *t; } sq; // (found: when it was; failed: when it was clear that it's on none of them)
static void sq_open(int k, const Watch *w, int ep, int off) {
  sp_open(k, w, ep, off);
  sp.on = 0; sp.quick = 1; ep_flight.on = 0;
  memset(&sq, 0, sizeof sq);
  sq.ep = ep; sq.at = now_at();
}
static void sq_shut(void) { sp.quick = 0; sp.play = sp.hunt = 0; ef_stop(); sfx(SFX_CLOSE); }
static void sq_missed(void) { sq.failed = now_at(); sq.btn = 0; sfx_nope(); } // (sp_step: it's nowhere that was searched)
static int sq_found(void) { // (sp_step: here it is. 1: go; a moment for it to be seen)
  if (!sq.found) { sq.found = now_at(); sfx(SFX_DONE); }
  return run(sq.found, 26) >= 1;
}
// (the page is drawn behind the player while the picture leaves it: this is where it comes from)
static void sq_behind(void) {
  if (!sq.found || wfly.phase != FLY_OUT) { if (wfly.phase != FLY_OUT) sq.found = 0; return; }
  wfly.card = sq.pic; wfly.seen = drawn_no;
}
static int sq_btn(int k, float x, float y, float w, const char *ic, const char *l, int main_) {
  const float in_ = win_item(4 + k);
  GROUP(0, 14 * (1 - in_), sink(key_of(41, k, 1), touch_on(x, y, w, 46)), x + w / 2, y + 23, in_);
  rrect(x, y, w, 46, 14, main_ ? RGBA(255, 255, 255, 255) : RGBA(255, 255, 255, 34));
  const unsigned c = main_ ? RGBA(16, 10, 14, 255) : TEXT;
  const int tw = text_w(16, l) + 26;
  icon_sc(ic, x + (w - tw) / 2 + 9, y + 23, 0.72f, c); text(x + (w - tw) / 2 + 26, y + 29, c, 16, l);
  if (sq.btn == k && !touch_mode) focus_ring_box(x, y, w, 46, 14);
  return win_up > 0.5f && hit((int)x, (int)y, (int)w, 46);
}
static void draw_ep_quick(void) {
  Found *f = ef_of(sp.key);
  const float x = (W - SQ_W) / 2, y = (H - SQ_H) / 2;
  sp_step();
  if (!sp.quick || screen != S_VIDEOS) return;
  WINDOW(127, GO_BACK, x, y, SQ_W, SQ_H);
  popup_backdrop(130, win_up);
  glass_ex(x, y, SQ_W, SQ_H, 1, 28);
  // ---- which it is ----
  const float px = x + 24, py = y + 24;
  EPic *e = ep_wide(sp.k, sp.poster, EP_CARD, 2);
  vita2d_texture *t = epic_tex(e);
  round_exp = 2;
  if (!t || epic_in(e) < 1) { // (till it's known what the wide one is: its poster)
    vita2d_texture *q = ep_small(sp.poster);
    if (q) { draw_cover_round(q, px, py, SQ_PW, SQ_PH, 16, RGBA(105, 100, 108, 255)); CLIP((int)px + 190, (int)py, (int)px + SQ_PW, (int)py + SQ_PH); draw_cover_round(q, px + SQ_PW - 132, py, 132, SQ_PH, 16, 0xFFFFFFFFu); }
    else skeleton(px, py, SQ_PW, SQ_PH, 16);
  }
  if (t) draw_cover_round(t, px, py, SQ_PW, SQ_PH, 16, RGBA(255, 255, 255, (int)(255 * epic_in(e))));
  round_exp = 3.5f;
  sq.pic = on_screen(px, py, SQ_PW, SQ_PH);
  { short en[3]; const int n = in_lines(TITLE, sp.name, 20, 196, 3, en); float ty = py + SQ_PH - 40 - (n - 1) * 24;
    for (int i = 0, a = 0; i < n; a = en[i++] + 1, ty += 24) { char l[200]; if (i == n - 1) snprintf(l, sizeof l, "%s", sp.name + a); else snprintf(l, sizeof l, "%.*s", en[i] - a, sp.name + a); bold(px + 18, ty, TEXT, 20, l, 200); }
    char l[40]; snprintf(l, sizeof l, sp.jav ? "Film" : sp.n == 1 ? "The episode" : "Episode %d", sq.ep); text(px + 18, py + SQ_PH - 18, with_alpha(TEXT, 210), 14, l); }
  // ---- how far it is: a ring that fills as the sources answer, a light going round it meanwhile ----
  int asked = 0, told = 0, tries = 0, lost = 0, now_ = -1; // (lost: that didn't answer)
  for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k); const FoundAt *a = &f->at[id];
    if (es_locked(id) || (!srcs_on(sp.jav, id) && a->st == FS_NOT && !sp.hunt && !sp.all)) continue;
    tries++; told += a->st == FS_GOT || a->st == FS_FAILED; lost += a->st == FS_FAILED;
    if (a->st == FS_ASKED) { asked++; if (now_ < 0) now_ = id; }
  }
  const float cx = px + SQ_PW + (SQ_W - 48 - SQ_PW) / 2 + 8, cy = py + 88, hit_ = sq.found ? cv_01(run(sq.found, 20)) : 0, sad = sq.failed ? cv_soft(run(sq.failed, 18)) : 0;
  const float much = follow_from(key_of(41, 0, 9), 0, sq.found ? 1 : sq.failed ? 0 : tries ? 0.06f + 0.86f * (told + 0.4f * asked) / tries : 0.04f, sq.found ? 0.34f : 0.09f);
  const float R = 52 + 5 * cv_bump(hit_);
  const unsigned hue = mix_col(ACC, DIM, sad);
  if (!eco_on) glow_box(cx - R, cy - R, 2 * R, 2 * R, R, 22 + 16 * cv_bump(hit_), with_alpha(hue, (int)(40 + 90 * cv_bump(hit_))));
  ring(cx, cy, R, 3.5f, RGBA(255, 255, 255, 30));
  if (much > 0.002f) arc(cx, cy, R, 3.5f, 0, fminf(1, much), hue);
  if (!sq.found && !sq.failed) {
    const float at = (float)((now_at() - sq.at) % 78) / 78;
    for (int k = 0; k < 6; k++) { const float a0 = at - 0.022f * k; arc(cx, cy, R, 3.5f, a0 - 0.022f, a0, with_alpha(TEXT, 210 - 34 * k)); }
    live();
  }
  if (sq.found) { // (a wave goes out of it, and what was being looked with turns into Play)
    const float o = cv_out3(run(sq.found, 24));
    ring(cx, cy, R + 34 * o, 2.5f * (1 - o) + 0.5f, with_alpha(ACC, (int)(200 * (1 - o))));
    for (int k = 0; k < 8; k++) { const float an = k * 0.7853982f + 0.39f, d = R + 10 + 26 * o; circle(cx + d * cosf(an), cy + d * sinf(an), 3.2f * (1 - o), with_alpha(k & 1 ? TEXT : ACC, (int)(255 * (1 - o)))); }
    live();
  }
  { const float g = cv_01(cv_part(hit_, 0, 0.55f)), b = cv_back(cv_part(hit_, 0.15f, 1));
    if (g < 1 && !sq.failed) { const float an = (float)((now_at() - sq.at) % 120) / 120 * 6.2831853f; icon_sc("search", cx + 7 * cosf(an), cy + 7 * sinf(an), (1 - g) * 1.35f, TEXT); }
    if (sq.failed) icon_sc("xmark", cx, cy, 1.3f * cv_back(run(sq.failed, 20)), DIM);
    if (sq.found && b > 0) { circle(cx, cy, 34 * b, RGBA(255, 255, 255, 255)); vc_tri(cx + 3 * b, cy, 13 * b, RGBA(16, 10, 14, 255)); } }
  // (what's being done, one line rolling into the next)
  char l[120];
  const LvPost *p = sp_post(sq.ep);
  if (sq.found && p) snprintf(l, sizeof l, "Found on %s", es_name(sp.src[sq.ep] - 1));
  else if (sq.failed) snprintf(l, sizeof l, "%s", !online_now() ? "Wi-Fi is off" : sp_brief(sq.ep) ? "Only a trailer" : "Not found");
  else if (p && sp.less && (sp.less == 1 || now_ < 0)) snprintf(l, sizeof l, "%s\u2026", es_name(sp.src[sq.ep] - 1));
  else if (now_ >= 0) snprintf(l, sizeof l, "%s\u2026", es_name(now_));
  else snprintf(l, sizeof l, "Getting ready\u2026");
  { static char last[120]; static unsigned at; static int before; if (strcmp(last, l)) { before = last[0] != 0 && sq.was; snprintf(last, sizeof last, "%s", l); at = now_at(); sq.was = 1; }
    const float r = before ? cv_out3(run(at, 16)) : 1; GROUP(0, 12 * (1 - r), 1, 0, 0, r); bold(cx - fminf(title_w(16, l), 180) / 2, py + 176, sq.found ? ACC : TEXT, 16, l, 180); }
  char from[120];
  const int tor = sq.found && p && lv_torrent_from(p->page, p->from, from, sizeof from); // (Debrid: under it the torrent's own source, in two short lines)
  if (tor) {
    char *rest = strstr(from, " \u00b7 ");
    if (rest) { *rest = 0; rest += strlen(" \u00b7 "); }
    text_center(cx, py + 194, with_alpha(TEXT, 190), 13, from);
    if (rest) text_fit(cx - fminf(text_w(12, rest), 196) / 2, py + 210, with_alpha(TEXT, 150), 12, rest, 196);
  }
  else if (!sq.failed) {
    char big[12] = "", s[64]; if (p) sp_lines(p, big, sizeof big);
    if (sq.found) snprintf(s, sizeof s, p && p->ready < 0 ? "It has to be fetched first" : big[0] ? "%s \u00b7 starting\u2026" : "Starting\u2026", big);
    else snprintf(s, sizeof s, sp.less == 2 ? "%s so far: looking for less" : sp.less ? "Found, checking its size" : now_ >= 0 ? "Checking the source" : "", big[0] ? big : "Large");
    text_center(cx, py + 196, with_alpha(TEXT, 150), 13, s);
  }
  // ---- the sources, in the order they're asked ----
  const float ly = py + SQ_PH + 20;
  { int shown = 0; int l_[24];
    for (int k = 0; k < srcs_n(sp.jav) && shown < COUNT(l_); k++) { const int id = srcs_at(sp.jav, k); if (!es_locked(id) && (srcs_on(sp.jav, id) || f->at[id].st != FS_NOT || sp.hunt || sp.all)) l_[shown++] = id; }
    const float gap = fminf(54, (SQ_W - 48.0f) / (shown ? shown : 1)), s = fminf(36, gap - 6), x0 = W / 2 - gap * (shown - 1) / 2;
    for (int k = 0; k < shown; k++) {
      const int id = l_[k]; const FoundAt *a = &f->at[id];
      const float lx = follow_from(key_of(42, id, 1), x0 + k * gap, x0 + k * gap, 0.2f), my = ly + 20;
      const int mine = sq.found && sp.src[sq.ep] == id + 1, no = !mine && (a->st == FS_GOT || a->st == FS_FAILED);
      const float ask = follow_from(key_of(42, id, 2), 0, a->st == FS_ASKED, 0.2f), off = follow_from(key_of(42, id, 3), 0, no || (sq.found && !mine), 0.14f), up = mine ? cv_spring(run(sq.found, 26)) : 0;
      const float sc = (0.88f + 0.12f * ask + 0.24f * up) * (0.9f + 0.1f * win_item(k < 8 ? k : 8));
      GROUP(0, -5 * up, sc, lx, my, (1 - 0.66f * off) * win_item(k < 8 ? k : 8));
      es_logo(id, lx - s / 2, my - s / 2, s);
      if (ask > 0.02f) { const float at = (float)((now_at() + k * 9) % 54) / 54; arc(lx, my, s / 2 + 5, 1.7f, at, at + 0.32f, with_alpha(ACC, (int)(255 * ask))); live(); }
      if (up > 0) { ring(lx, my, s / 2 + 5, 1.8f, with_alpha(ACC, (int)(255 * cv_01(up)))); circle(lx + s / 2, my - s / 2, 8 * up, ACC); icon_sc("check", lx + s / 2, my - s / 2, 0.42f * up, TEXT); }
    } }
  // ---- what can be done ----
  const float by = y + SQ_H - 62;
  int act = -1, n = 0;
  const int more = sq.failed && sp_others() && online_now();
  const char *IC[3], *NM[3]; int DO[3];
  if (more) { IC[n] = "search"; NM[n] = "Search the other sources"; DO[n++] = 0; }
  else if (sq.failed && (lost || !online_now())) { IC[n] = "refresh"; NM[n] = "Try again"; DO[n++] = 1; }
  IC[n] = "layers"; NM[n] = "Details"; DO[n++] = 2;
  IC[n] = "xmark"; NM[n] = "Cancel"; DO[n++] = 3;
  if (sq.btn >= n) sq.btn = n - 1;
  { const float w0 = n == 3 ? 260 : 0, w = (SQ_W - 48 - w0 - 12 * (n - 1)) / (n == 3 ? 2 : n); float bx = x + 24;
    for (int k = 0; k < n; k++) { const float bw = n == 3 && !k ? w0 : w; if (sq_btn(k, bx, by, bw, IC[k], NM[k], n == 3 && !k)) act = k; bx += bw + 12; } }
  win_done(28);
  in.pressed |= stick_dirs();
  if (sq.found) { if (in.pressed & SCE_CTRL_CIRCLE) sq_shut(); return; }
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int to = sq.btn + (in.pressed & SCE_CTRL_RIGHT ? 1 : -1); if (to >= 0 && to < n) { sq.btn = to; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_CROSS) act = sq.btn;
  if (away(x, y, SQ_W, SQ_H) || (in.pressed & SCE_CTRL_CIRCLE)) { in.tap = 0; sq_shut(); return; }
  if (act < 0) return;
  in.tap = 0;
  switch (DO[act]) {
    case 0: sq.failed = 0; sp.play = sp.hunt = sq.ep; sp.news = -1; sfx(SFX_SELECT); break;
    case 1: for (int k = 0; k < ES_MAX; k++) if (f->at[k].st == FS_FAILED) f->at[k].st = FS_NOT; sq.failed = 0; sp.play = sq.ep; sp.news = -1; sfx(SFX_SELECT); break;
    case 2: { sp.quick = 0; sp.on = 1; sp.play = sp.hunt = 0; sp.sel = sq.ep <= sp.n ? sq.ep - 1 : 0; sp.at = now_at(); sfx(SFX_OPEN); break; } // (its page, and the search goes on there)
    case 3: sq_shut(); break;
  }
}
