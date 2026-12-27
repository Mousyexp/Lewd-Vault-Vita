// The rear touchpad: what each half of it does (Settings › Rear touchpad: a window with the Vita's
// back drawn, each half chosen on its own), and a sign at the top right whenever it's touched (shown at
// least two seconds, fading in and out). Compiled inside main.c, after the full views (their zoom).
enum { REAR_DEFAULT, REAR_BOTH, REAR_SCROLL, REAR_SWIPE, REAR_VOLUME, REAR_ZOOM, REAR_OFF, REAR_N };
static const char *const REAR_NAME[REAR_N] = {"", "Scroll and swipe", "Scroll only", "Swipe only", "Video volume", "Zoom", "Off"};
static const char *const REAR_ABOUT[REAR_N] = {"",
  "Up and down scroll lists; across goes to the next or the one before (as it was)",
  "Up and down scroll lists and pages; across does nothing",
  "Across goes to the next or the one before; up and down do nothing",
  "Up and down make the video louder or quieter",
  "Up and down zoom the picture in the full view",
  "That half does nothing at all (no accidental touches)"};
static const char *const REAR_ICON[REAR_N] = {"", "touchpad", "scroll", "swipe", "film", "zoom", "xmark"};
static int rear_of(int right) { int v = right ? cfg.rear_r : cfg.rear_l; return v > 0 && v < REAR_N ? v : REAR_OFF; } // (not chosen: nothing)
static unsigned rear_seen_at, rear_first_at; // (the last frame a finger was on it; when this touch began)
static int rear_half; // (the half the finger is on: 0 left, 1 right)
static float rear_vol_acc;
// After the input is read: the touchpad's movement kept or turned into what its half does
static void rear_apply(void) {
  if (!in.back_on) { rear_first_at = 0; return; }
  // (calmer: the touchpad's raw movement is small and jittery. Nothing until the finger has gone
  //  14 px one way; then locked to that way (up-down or across) for the touch; smoothed; a step
  //  back of under 3 px against the way it's going ignored; and twice the movement for scrolls)
  static float accx, accy, sdx, sdy;
  static int lock; // 0 not yet, 1 up and down, 2 across
  if (!rear_first_at) { rear_first_at = frame_no; rear_half = in.back_x0 >= W / 2; rear_vol_acc = 0; accx = accy = sdx = sdy = 0; lock = 0; }
  int what = rear_of(rear_half);
  if (what != REAR_OFF) rear_seen_at = frame_no;
  if (!lock) {
    accx += in.bdx; accy += in.bdy;
    if (fabsf(accy) > 14 && fabsf(accy) > 1.4f * fabsf(accx)) lock = 1;
    else if (fabsf(accx) > 14 && fabsf(accx) > 1.4f * fabsf(accy)) lock = 2;
    in.bdx = in.bdy = 0;
    if (!lock) return;
  }
  float rx = lock == 2 ? in.bdx : 0, ry = lock == 1 ? in.bdy : 0;
  if (sdy * ry < 0 && fabsf(ry) < 3) ry = 0;
  if (sdx * rx < 0 && fabsf(rx) < 3) rx = 0;
  sdy = sdy * 0.55f + ry * 0.45f;
  sdx = sdx * 0.55f + rx * 0.45f;
  in.bdy = sdy * 2.0f;
  in.bdx = sdx;
  switch (what) {
    case REAR_SCROLL: in.bdx = 0; break;
    case REAR_SWIPE: in.bdy = 0; break;
    case REAR_VOLUME: {
      rear_vol_acc -= in.bdy;
      int steps = (int)(rear_vol_acc / 14);
      if (steps) {
        rear_vol_acc -= steps * 14;
        cfg.volume += steps * 5;
        if (cfg.volume < 0) cfg.volume = 0;
        if (cfg.volume > 150) cfg.volume = 150;
        if (vid) lv_video_set_volume(vid, cfg.volume * 32768 / 100);
        if (wv_vid) lv_video_set_volume(wv_vid, cfg.volume * 32768 / 100);
        char m[40];
        snprintf(m, sizeof m, "Volume %d%%", cfg.volume);
        say(m);
        cfg_save();
      }
      in.bdx = in.bdy = 0;
      break;
    }
    case REAR_ZOOM: {
      float f = 1 - in.bdy * 0.01f;
      if (screen == S_VIEWER) zoom = fminf(6, fmaxf(1, zoom * f));
      else if (screen == S_WEBVIEW) wzoom = fminf(6, fmaxf(1, wzoom * f));
      in.bdx = in.bdy = 0;
      break;
    }
    case REAR_OFF: in.bdx = in.bdy = 0; in.back_on = 0; break;
  }
}
// A sign's box, like a Windows notification: at the top right, over everything there (taps go
// through it: it takes none), a nearly square, see-through card: the app's name and the event's icon
// on top, the message wrapped under it. slot 0 the top one, 1 under it (its top passed back).
static int sign_wrap_lines(const char *s, int size, int w) {
  int lines = 1, cur = 0;
  char word[128];
  while (*s) {
    int n = 0;
    while (*s && *s != ' ' && n < 127) word[n++] = *s++;
    word[n] = 0;
    while (*s == ' ') s++;
    int ww = text_w(size, word), sp = cur ? text_w(size, " ") : 0;
    if (cur && cur + sp + ww > w) { lines++; cur = ww; } else cur += sp + ww;
  }
  return lines;
}
static int sign_next_y = 8;
// show: 0..1, how far in it has slid (it slides in from the right and back out there, fading as it goes)
static void sign_box(int slot, const char *ic, unsigned col, const char *msg, float show, int compact) {
  if (show <= 0) return;
  const float e = show;
  int full = (int)(255 * e), a = (int)(105 * e); // (the card well see-through, its words clear)
  const int w = 140, pad = 10;
  int lines = sign_wrap_lines(msg, 12, compact ? w - pad * 2 - 26 : w - pad * 2);
  if (lines > 4) lines = 4;
  int h = compact ? 16 + lines * 16 : 34 + lines * 16 + 10;
  if (!compact && h < 76) h = 76; // (nearly square, small)
  const int x = W - w - 8, y = slot ? sign_next_y : 8;
  GROUP((1 - e) * (w + 16), 0, 1, 0, 0, 1);
  sign_next_y = y + h + 6;
  unsigned tint = mix_col(SURF2, col, 0.22f);
  rrect(x, y + 2, w, h, 6, RGBA(0, 0, 0, a * 60 / 255));             // (its shadow)
  rrect(x, y, w, h, 6, with_alpha(tint, a));                            // (the glass)
  if (compact) { // (the rear touchpad's: no head, its icon beside the words)
    rrect(x, y + 6, 3, h - 12, 1, with_alpha(col, a));
    icon(ic, x + pad + 8, y + h / 2, with_alpha(col, full));
    text_wrap(x + pad + 24, y + 21, with_alpha(TEXT, full), 12, msg, w - pad * 2 - 26, 16);
    return;
  }
  (void)pad;
}
// (the app's own events: a wider card reaching further in from the right, its icon in a disc and a
//  few large words beside it, no head)
static unsigned ev_at;
static void ev_box(int slot, const char *ic, unsigned col, const char *msg, float show) {
  if (show <= 0) return;
  const float e = cv_01(show);
  int full = (int)(255 * e), a = (int)(150 * e);
  const int w = 250;
  int lines = sign_wrap_lines(msg, 17, w - 78);
  if (lines > 2) lines = 2;
  int h = lines > 1 ? 74 : 56;
  const int x = W - w - 14; const float y0 = slot ? sign_next_y : 8, yf = follow(key_of(37, 3, 0), y0), y = floorf(yf); // (another sign above it come or gone: it makes room)
  GROUP((1 - show) * (w + 24), yf - y, 1, 0, 0, 1);
  sign_next_y = y + h + 6;
  unsigned tint = mix_col(SURF2, col, 0.22f);
  rrect_round(x, y + 3, w, h, 18, RGBA(0, 0, 0, a * 70 / 255));
  rrect_round(x, y, w, h, 18, with_alpha(tint, a + 60 > 255 ? 255 : a + 60));
  { const float pop = 1 + 0.35f * cv_bump(run(ev_at + 8, 20)); circle(x + 32, y + h / 2, 17 * pop, with_alpha(col, full * 110 / 255)); icon_pop(ic, x + 32, y + h / 2, pop, with_alpha(TEXT, full)); }
  text_wrap(x + 60, y + (lines > 1 ? 31 : 35), with_alpha(TEXT, full), 17, msg, w - 72, 22);
}
// The sign: at the top right (sign_box), the touchpad's icon and what that half is doing; two seconds at
// least, fading in and out
static void rear_sign_draw(void) {
  if (!rear_seen_at || screen == S_CALC || screen == S_COVER || screen == S_PIN) return;
  static Spring in_;
  static unsigned seen;
  if (fresh(&seen)) in_ = (Spring){0, 0};
  const int stay = frame_no - rear_seen_at < 120; // (two seconds)
  const float show = spring(&in_, stay, stay ? 0.3f : 0.24f, 1, 0.003f);
  if (!stay && show <= 0) { rear_seen_at = 0; return; }
  const char *what = REAR_NAME[rear_of(rear_half)];
  char l[80];
  snprintf(l, sizeof l, "Rear touchpad: %s", what);
  sign_box(0, "touchpad", ACC, l, show, 1);
}

// ----- the window: the Vita's back, each half chosen -----
static int rw_half, rw_sel; // (rw_open: screens/settings.c)
static void rear_window_open(void) { rw_open = 1; rw_half = 0; rw_sel = rear_of(0) - 1; sfx(SFX_OPEN); }
static void draw_rear_window(void) {
  const int px = 24, py = 20, pw = W - 48, ph = H - 40;
  WINDOW(120, GO_BACK, px, py, pw, ph);
  popup_alone(120, win_up);
  rrect(px, py, pw, ph, 24, SURF);
  icon("touchpad", px + 34, py + 32, ACC);
  title(px + 56, py + 41, TEXT, 24, "Rear touchpad");
  text(px + pw - 24 - text_w(13, "←→ half  ·  ↑↓ choose  ·  ○ done"), py + 38, FAINT, 13, "←→ half  ·  ↑↓ choose  ·  ○ done");
  // the Vita's back, as it is: the body, the camera, the touchpad with its two finger grips
  const float bx = px + 30, by = py + 70, bw = 420, bh = 236;
  rrect_round(bx - 2, by + 4, bw + 4, bh, bh / 2 - 6, RGBA(0, 0, 0, 90));
  rrect_round(bx, by, bw, bh, bh / 2 - 8, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.3f));
  sheen(bx, by, bw, bh, bh / 2 - 8, 0, 0.6f, 18);
  circle(bx + bw / 2, by + 22, 7, RGBA(10, 10, 12, 255)); // (the camera)
  circle(bx + bw / 2, by + 22, 3, with_alpha(ACC, 120));
  text_center(bx + bw / 2, by + bh - 16, FAINT, 11, "PS Vita");
  const float tx = bx + 78, ty = by + 46, tw = bw - 156, th = bh - 90;
  static unsigned set_at[2]; // (when a half was given something else to do)
  for (int h = 0; h < 2; h++) rrect(tx + h * tw / 2 + (h ? 1 : 0), ty, tw / 2 - 1, th, 16, with_alpha(BG, 255));
  { // (the chosen half's light, going across from one to the other)
    static Slide half;
    const float hx = tx + rw_half * tw / 2 + (rw_half ? 1 : 0);
    SOFT(slide_to(&half, hx, tw / 2 - 1));
    const float lx_ = half.l.x, lw_ = half.r.x - half.l.x;
    rrect(lx_, ty, lw_, th, 16, with_alpha(ACC, 70));
    ring_r(lx_ - 3, ty - 3, lw_ + 6, th + 6, rrect_r(lw_, th, 16) + 3, 1, ACC);
  }
  for (int h = 0; h < 2; h++) {
    float hx = tx + h * tw / 2;
    const float on = on_off(key_of(37, 1, h), h == rw_half);
    icon_pop(REAR_ICON[rear_of(h)], hx + tw / 4, ty + th / 2 - 12, set_at[h] ? pop_sc_at(set_at[h]) : 1, mix_col(DIM, ACC, on));
    text_center(hx + tw / 4, ty + th / 2 + 18, mix_col(DIM, TEXT, on), 12, REAR_NAME[rear_of(h)]);
    if (hit(hx, ty, tw / 2, th)) { rw_half = h; rw_sel = rear_of(h) - 1; sfx(SFX_TICK); }
  }
  // the finger grips either side, and a dot where a finger is on the real one now
  rrect_round(bx + 22, by + bh / 2 - 34, 30, 68, 15, with_alpha(BG, 200));
  rrect_round(bx + bw - 52, by + bh / 2 - 34, 30, 68, 15, with_alpha(BG, 200));
  text_center(bx + bw / 2, ty - 8, FAINT, 11, "your left hand's side  ·  your right hand's side");
  {
    static Spring fx_; static float fy_; // (the pad's own place for it: seen only while it's touched)
    const float seen_ = follow_from(key_of(37, 1, 2), 0, in.back_on, 0.35f);
    if (in.back_on) {
      const float to = tx + (in.back_x0 >= 0 ? in.back_x0 / (float)W : 0) * tw;
      if (seen_ < 0.1f) { fx_ = (Spring){to, 0}; fy_ = 0; }
      spring(&fx_, to, 0.5f, 1, 0.2f);
      fy_ = fminf(th / 2 - 14, fmaxf(14 - th / 2, fy_ + in.bdy * 0.25f));
    }
    if (seen_ > 0) { SOFT(1); circle(fx_.x, ty + th / 2 + fy_, 9 * seen_, with_alpha(ACC, (int)(200 * seen_))); ring(fx_.x, ty + th / 2 + fy_, 9 + 7 * turning(45) * seen_, 1.5f, with_alpha(ACC, (int)(160 * seen_ * (1 - turning(45))))); }
  }
  // the presets for the chosen half
  const float lx = bx + bw + 30, lw = px + pw - 24 - lx;
  roll_text(key_of(37, 1, 3), lx, py + 86, DIM, 14, rw_half ? "The right half" : "The left half", 0);
  for (int k = 0; k < REAR_N - 1; k++) { const float e = win_item(k); GROUP(0, 14 * (1 - e), 1, 0, 0, e); rrect(lx, py + 100 + k * 46, lw, 40, 14, with_alpha(SURF2, 110)); }
  row_light(37, lx, py + 100 + rw_sel * 46, 0, lw, 40, 14, SURF2);
  for (int k = 0; k < REAR_N - 1; k++) {
    int v = k + 1, on = k == rw_sel, cur = rear_of(rw_half) == v;
    float ry = py + 100 + k * 46;
    const float e = win_item(k), is = on_off(key_of(37, 2, k), cur);
    GROUP(0, 14 * (1 - e), 1, 0, 0, e);
    if (is > 0) rrect(lx, ry + 20 * (1 - is), 5, fmaxf(1, 40 * is), 2, ACC);
    icon(REAR_ICON[v], lx + 24, ry + 20, mix_col(DIM, ACC, is));
    text_fit(lx + 44, ry + 26, mix_col(DIM, TEXT, is), 15, REAR_NAME[v], lw - 80);
    if (is > 0) { GROUP(0, 0, 0.5f + 0.5f * cv_back(is), lx + lw - 24, ry + 20, is); text(lx + lw - 30, ry + 27, ACC, 18, "\u2713"); }
    if (on) focus_ring_box(lx, ry, lw, 40, 14);
    if (hit(lx, ry, lw, 40)) { rw_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  text_fit(bx, by + bh + 34, FAINT, 13, REAR_ABOUT[rw_sel + 1], bw + 20);
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { rw_half ^= 1; rw_sel = rear_of(rw_half) - 1; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_DOWN) { rw_sel = (rw_sel + 1) % (REAR_N - 1); sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { rw_sel = (rw_sel + REAR_N - 2) % (REAR_N - 1); sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_CROSS) {
    if (rear_of(rw_half) != rw_sel + 1) set_at[rw_half] = now_at();
    if (rw_half) cfg.rear_r = rw_sel + 1; else cfg.rear_l = rw_sel + 1;
    cfg_save();
    sfx(SFX_TOGGLE);
  }
  win_done(24);
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && (in.tap_x < px || in.tap_x > px + pw || in.tap_y < py || in.tap_y > py + ph))) { rw_open = 0; sfx(SFX_CLOSE); }
  in.pressed = 0; in.tap = 0; in.touching = 0;
}

// ---------- the same sign for the app's events ----------
// A save starting, done or failed; Google Drive syncing and done;
// Favourites from Drive. Under the rear touchpad's sign when both show; the newest replaces the one
// before. Two and a half seconds at least, fading in and out.
static char ev_text[96];
static const char *ev_icon;
static unsigned ev_col;
static void ev_notice(const char *ic, unsigned col, const char *fmt, ...) {
  va_list a;
  va_start(a, fmt);
  vsnprintf(ev_text, sizeof ev_text, fmt, a);
  va_end(a);
  ev_icon = ic; ev_col = col; ev_at = now_at();
}
// (each frame: what changed, said)
static void ev_watch(void) {
  static int was_drive = -1;
  int ds = flag_get(drive.state);
  if (decoy_session) { was_drive = ds; return; }
  if (was_drive >= 0 && ds != was_drive && !drive.signing && screen != S_DRIVE) { // (its page says it itself)
    if (drive.quiet) { // (one that came by itself: only what's worth knowing)
      const int in_ = drive.got[0], out = drive.got[2];
      if (ds == DRV_DONE && in_ && out) ev_notice("cloud", ACC, "From Google Drive: %d new, %d deleted", in_, out);
      else if (ds == DRV_DONE && in_) ev_notice("cloud", ACC, "From Google Drive: %d new", in_);
      else if (ds == DRV_DONE && out) ev_notice("cloud", ACC, "Deleted on another device: %d", out);
      else if (ds == DRV_FAILED && drive.ask) ev_notice("info", ACC2, "Google Drive needs an answer (Settings)");
      else if (ds == DRV_FAILED && !drive_signed_in()) ev_notice("info", ACC2, "Google Drive: sign in again (Settings)");
    }
    else if (ds == DRV_SYNCING) ev_notice("refresh", ACC, "Google Drive: syncing\u2026");
    else if (ds == DRV_DONE) ev_notice("refresh", ACC, "Google Drive: in step");
    else if (ds == DRV_FAILED) ev_notice("xmark", ACC2, "Google Drive: the sync didn't finish");
  }
  was_drive = ds;
}
static void ev_sign_draw(void) {
  if (!ev_at || screen == S_CALC || screen == S_COVER || screen == S_PIN) return;
  static Spring in_;
  static unsigned seen;
  if (fresh(&seen)) in_ = (Spring){0, 0};
  const int stay = frame_no - ev_at < 150; // (two and a half seconds)
  const float show = spring(&in_, stay, stay ? 0.26f : 0.24f, stay ? 0.8f : 1, 0.003f);
  if (!stay && show <= 0) { ev_at = 0; return; }
  int rear_up = rear_seen_at && frame_no - rear_seen_at < 140;
  ev_box(rear_up ? 1 : 0, ev_icon ? ev_icon : "info", ev_col, ev_text, show);
}
