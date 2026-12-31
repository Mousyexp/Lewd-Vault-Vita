// The slideshow as it runs: its time, and what's drawn over its picture.
// (part of main.c's one translation unit: #included there, in order; see main.c)
//
// At rest two small things lie at the screen's foot and the picture has the rest: a thin line, this slide's time, and in
// a session a little disc in the corner with the level reached, its ring the level's time. A tap or a button brings up
// the rest for a few seconds: the disc grows, the levels unroll from it as a bar with a heart at its tip, what's next and
// when, and what the buttons do, as they look on the pad (they can be tapped too). A new level comes to the middle,
// is made much of for two seconds and goes back to its corner.
//
// ✕ stops the time (the slide's, the session's, a clip's) and lets it go on; □ gives a heart; △, held, goes on to the
// next level (its ring fills up; let go sooner, it runs back); ← brings back the one seen before, whatever the order.
// The time waits as well while the picture is zoomed in, or its details or its options are open.

// ---------- its time ----------
static float slide_t;                           // (how long this one's been there to be seen, in 60ths of a second)
static float slide_len = 1;                     // (the seconds it has, as it began: a session's pace goes on changing)
static unsigned slide_of, slide_wait;           // (which one it is: show_no; and how long it hasn't been there yet)
static int clip_round; static int64_t clip_was; // (a clip: how often it's been round, and where it was)
static unsigned slide_stop_at;                  // (✕: when)
static float slide_was, swoosh_f; static unsigned swoosh_at; // (its line, as the last one left it)
static int slide_waits(void) { return slide_stop || details || details_y > 0.02f || zoom > 1.01f || vo_open; }
// How much of its time is gone: a picture's by its pace; a clip or GIF in a session has half as long again (the PC's
// 1.5x), any other clip as many whole rounds as the interval asks for
static float slide_part(void) {
  if (vid && !vid_clip && !ss.on) {
    const double dur = lv_video_duration(vid) / 1000.0, pos = lv_video_pos(vid) / 1000.0;
    if (dur > 0) return (float)((clip_round + fmin(1, pos / dur)) / fmax(1, ceil(slide_len / dur - 0.1)));
    return slide_t / (fmaxf(slide_len, 10) * 60); // (its length isn't known: not for ever)
  }
  return slide_t / (slide_len * (ss.on && (vid || vgif) ? 1.5f : 1) * 60);
}
// (a frame of it. here: its own picture is on the screen, or there's none to come)
static void slide_run(int here) {
  if (slide_of != show_no) {
    slide_of = show_no; slide_t = 0; slide_wait = 0; clip_round = 0; clip_was = 0; slide_len = pace_now();
    swoosh_f = slide_was; swoosh_at = slide_was > 0.02f ? now_at() : 0;
  }
  if (vid && !vid_clip) {
    const int64_t pos = (int64_t)lv_video_pos(vid), dur = (int64_t)lv_video_duration(vid);
    if (dur > 0 && pos < dur / 4 && clip_was > dur * 3 / 4) clip_round++;
    clip_was = pos;
  }
  if (slide_waits()) return;
  if (here || ++slide_wait > 240) slide_t += ft; // (one that takes for ever: as if it were there)
}
// The ones seen before this one, to go back to: the session's order, and the shuffled one, have none of their own
static int seen_i[24], nseen, seen_gen;
static int slide_back_k(void) {
  if (seen_gen != vgen) nseen = 0; // (other numbers for them all)
  while (nseen) { const int i = seen_i[--nseen]; for (int k = 0; k < nshown; k++) if (shown[k] == i && k != vk && !is_locked(i)) return k; }
  return -1;
}
// On to the next (1; 0: by itself), or back to the last one seen (-1)
static void slide_go(int dir) {
  if (nshown < 1) return;
  int k;
  if (dir < 0) {
    if ((k = slide_back_k()) < 0) { if (ss.on || nshown < 2) { sfx_nope(); return; } k = (vk + nshown - 1) % nshown; }
    view_go(k, -1, 0);
    return;
  }
  if (ss.on) {
    if ((k = session_pick(vk)) < 0) { slideshow = 0; say("Nothing more at this level"); return; }
  } else { k = slide_next_k(); ss_pre_k = -1; }
  if (k < 0 || k == vk || k >= nshown) { slide_t = 0; clip_round = 0; return; } // (the only one there is: again)
  if (seen_gen != vgen) { nseen = 0; seen_gen = vgen; }
  if (nseen == COUNT(seen_i)) memmove(seen_i, seen_i + 1, (size_t)--nseen * sizeof *seen_i);
  seen_i[nseen++] = shown[vk];
  view_go(k, dir, 0);
}
static void slide_begin(void) { slide_stop = 0; slide_stop_at = 0; lvl_at = 0; nseen = 0; slide_was = 0; swoosh_at = 0; slide_of = show_no - 1; sfx(SFX_SLIDESHOW); }
static void slide_pause(void) {
  slide_stop = !slide_stop; slide_stop_at = now_at();
  if (vid) lv_video_pause(vid, slide_stop);
  if (vgif) vgif->hold = slide_stop;
  sfx_toggle(!slide_stop);
  chrome_until = frame_no + (slide_stop ? 150 : 60);
}

// ---------- △ held: on to the next level ----------
static float skip_f; static int skip_held; static unsigned skip_told; // (how far; it went off in this hold; let go too soon: since)
// (a frame of it: 1 as it goes off)
static int skip_run(void) {
  const int down = (in.now & SCE_CTRL_TRIANGLE) != 0, can = level_next() > 0;
  if (in.pressed & SCE_CTRL_TRIANGLE) {
    skip_told = 0;
    if (can) charge_begin(0); else { sfx_nope(); say("That's the last level"); }
  }
  if (!down) {
    if (skip_f > 0.02f && !skip_held && !skip_told) skip_told = now_at();
    skip_held = 0;
    if (skip_f > 0) charge_end();
  }
  if (down && can && !skip_held) {
    if ((skip_f += ft / 34) >= 1) { skip_f = 0; skip_held = 1; charge_end(); return level_skip(); }
    live();
  } else if (skip_f > 0) { skip_f = skip_f * decay(0.84f) - 0.002f * ft; if (skip_f < 0) skip_f = 0; live(); }
  return 0;
}

// ---------- what the buttons do ----------
typedef struct { int kind; const char *what; Rect r; } Hint;
// (they lie in a row: where each is, for the finger and for the drawing)
static int slide_hints(Hint *h) {
  const int lv = ss.on && ss.nst > 0, more = level_next() > 0;
  int n = 0;
  h[n++] = (Hint){PB_CROSS, slide_stop ? "Go on" : "Pause", {0}};
  h[n++] = (Hint){PB_SQUARE, "Milked", {0}};
  if (!lv) h[n++] = (Hint){PB_TRI, "Details", {0}};
  else if (more) h[n++] = (Hint){PB_TRI, "Hold: next level", {0}};
  h[n++] = (Hint){PB_CIRCLE, "Leave", {0}};
  float w = 0;
  for (int k = 0; k < n; k++) w += 50 + text_w(15, h[k].what) + (k ? 6 : 0);
  float x = lv ? 104 : (W - w) / 2;
  for (int k = 0; k < n; k++) { h[k].r = (Rect){x, H - 68, 50 + text_w(15, h[k].what), 42}; x += h[k].r.w + 6; }
  return n;
}
// (a tap on one of them: which button it's for, 0 for none)
static unsigned slide_tapped(void) {
  static const unsigned B[] = {[PB_TRI] = SCE_CTRL_TRIANGLE, [PB_SQUARE] = SCE_CTRL_SQUARE, [PB_CIRCLE] = SCE_CTRL_CIRCLE, [PB_CROSS] = SCE_CTRL_CROSS};
  Hint h[4];
  const int n = slide_hints(h);
  for (int k = 0; k < n; k++) if (in.tap_x >= h[k].r.x && in.tap_x < h[k].r.x + h[k].r.w && in.tap_y >= h[k].r.y && in.tap_y < h[k].r.y + h[k].r.h) return B[h[k].kind];
  return 0;
}

// ---------- drawn ----------
// The level's disc: its number, and its time as the ring. n0: the number it's turning from, `flip` of the way
static void level_disc(float cx, float cy, float r, float q, int n, int n0, float flip, float a) {
  const float th = 1 + r * 0.05f, big = 30;
  GROUP(0, 0, 1, 0, 0, a);
  circle(cx, cy + 1.5f, r + 1.5f, RGBA(0, 0, 0, 110));
  circle(cx, cy, r, RGBA(18, 10, 15, 200));
  ring(cx, cy, r - th - 1, th, with_alpha(TEXT, 46));
  if (q > 0.004f) arc(cx, cy, r - th - 1, th, 0, fminf(1, q), ACC);
  char s[8], s0[8]; snprintf(s, sizeof s, "%d", n); snprintf(s0, sizeof s0, "%d", n0);
  if (r <= 15) { title_center(cx, cy + 5, TEXT, 14, s); return; }
  SOFT(1);
  GROUP(0, 0, r / 32, cx, cy, 1);
  if (flip < 1) { GROUP(0, -22 * cv_in2(flip * 2), 1, 0, 0, 1 - cv_01(flip * 2)); title_center(cx, cy + big * 0.35f, TEXT, (int)big, s0); }
  const float e = cv_part(flip, 0.4f, 1);
  if (e > 0) { GROUP(0, 22 * (1 - cv_back(e)), 1, 0, 0, cv_01(e * 2)); title_center(cx, cy + big * 0.35f, TEXT, (int)big, s); }
}
static void slide_draw(float up) {
  const float clear = 1 - cv_01(details_y * 2.5f), part = cv_01(slide_part());
  slide_was = part;
  if (clear <= 0) return;
  GROUP(0, 0, 1, 0, 0, clear);
  const int lv = ss.on && ss.nst > 0, k = stage_now();
  const float rest = 1 - up, dim = on_off(key_of(55, 1, 1), slide_stop), breath = 1 - dim * (0.35f + 0.25f * wave(0.05f, 0));
  // (a new level: how far its disc is out in the middle, and what's drawn there)
  const float lu = lvl_at ? run(lvl_at, 170) : 1, out = lu < 1 ? cv_back(cv_part(lu, 0, 0.2f)) * (1 - cv_soft(cv_part(lu, 0.82f, 1))) : 0, aside_ = 1 - cv_01(out);
  if (lu >= 1) lvl_at = 0;
  if (up > 0) grad(0, H - (lv ? 168 : 112), W, lv ? 168 : 112, RGBA(0, 0, 0, 255), 0, (int)(225 * up), 0);
  if (out > 0) glow(W / 2, H - 92, 230, RGBA(0, 0, 0, (int)(200 * cv_01(out))));

  // --- this slide's time: a line along the foot. As the next one comes, what was filled shoots off its end ---
  {
    const float x = cv_mix(12, 24, up), w = W - 2 * x, h = cv_mix(3, 6, up), y = H - cv_mix(7, 17, up) - h / 2, r = h / 2;
    rrect_round(x - 1, y - 1, w + 2, h + 2, r + 1, RGBA(0, 0, 0, 70));
    rrect_round(x, y, w, h, r, with_alpha(TEXT, (int)(44 + 20 * up)));
    const float su = swoosh_at ? run(swoosh_at, 22) : 1;
    if (su < 1) {
      const float a = w * swoosh_f * cv_out3(su), b = w * (swoosh_f + (1 - swoosh_f) * cv_out2(fminf(1, su * 1.5f)));
      if (b - a > h) rrect_round(x + a, y, b - a, h, r, with_alpha(ACC, (int)(230 * (1 - cv_in2(su)))));
    } else swoosh_at = 0;
    const float f = w * part, lit = (rest * 0.72f + up) * breath;
    if (f > 0.5f) {
      rrect_round(x, y, fmaxf(h, f), h, r, with_alpha(ACC, (int)(255 * lit)));
      const float tip = x + fmaxf(r, f - r * 0.4f);
      glow(tip, y + r, 5 + 9 * up, with_alpha(ACC, (int)(170 * lit)));
      circle(tip, y + r, r + 0.6f + 1.6f * up, with_alpha(mix_col(ACC, RGBA(255, 255, 255, 255), 0.75f), (int)(255 * lit)));
    }
  }
  // (stopped, with nothing else up: two small bars say so)
  if (dim > 0.01f && rest > 0.01f) {
    const float cx = lv ? 62 : 30, cy = H - 34;
    GROUP(0, 0, 0.6f + 0.4f * dim, cx, cy, dim * rest * aside_ * 0.85f);
    circle(cx, cy, 12, RGBA(18, 10, 15, 190));
    rrect_round(cx - 4.5f, cy - 5, 3, 10, 1.5f, TEXT); rrect_round(cx + 1.5f, cy - 5, 3, 10, 1.5f, TEXT);
  }

  // --- the levels: a bar of them all, unrolled from the disc, a heart where the time is ---
  const double lms = level_ms();
  const float q = lv ? cv_01((float)((ss.ms - k * lms) / lms)) : 0;
  if (lv && up > 0.004f && aside_ > 0.004f) {
    const float x = 112, w = (W - 24 - x) * cv_out3(up), y = H - 86, gap = 5, sw = (w - gap * (ss.nst - 1)) / ss.nst, h = 9;
    GROUP(0, 26 * (1 - up), 1, 0, 0, cv_01(up) * aside_);
    char a[32], b[64];
    if (ss.st_lo[k] == ss.st_hi[k]) snprintf(a, sizeof a, "Level %d", ss.st_hi[k]); else snprintf(a, sizeof a, "Levels %d to %d", ss.st_lo[k], ss.st_hi[k]);
    title(x, y - 13, TEXT, 21, a);
    snprintf(b, sizeof b, "of %d", ss.st_hi[ss.nst - 1]);
    text(x + title_w(21, a) + 8, y - 13, with_alpha(TEXT, 165), 15, b);
    const int left = (int)ceil(((k + 1) * lms - ss.ms) / 1000);
    if (k < ss.nst - 1) snprintf(b, sizeof b, "Level %d in %d:%02d", ss.st_hi[k + 1], left / 60, left % 60);
    else snprintf(b, sizeof b, left > 0 ? "The last level, %d:%02d more" : "The last level", left / 60, left % 60);
    if (so.sleep) { const int s = (int)(SLEEPS[so.sleep] - ss.play_ms / 60000) + 1; const size_t n = strlen(b); snprintf(b + n, sizeof b - n, "  \u00b7  sleep in %d min", s); }
    text(W - 24 - text_w(15, b), y - 13, with_alpha(TEXT, 215), 15, b);
    for (int j = 0; j < ss.nst; j++) {
      const float sx = x + j * (sw + gap), f = j < k ? 1 : j == k ? q : 0, fresh_ = j == k - 1 && lvl_at ? 1 - cv_01(lu * 3) : 0;
      rrect_round(sx, y, sw, h, h / 2, with_alpha(TEXT, 50));
      if (f > 0) rrect_round(sx, y, fmaxf(h, sw * f), h, h / 2, with_alpha(mix_col(ACC, TEXT, fresh_), j < k ? 200 : 255));
      if (j == k) {
        const float hx = sx + fmaxf(h / 2, sw * f), beat = slide_stop ? 0 : cv_bump(cv_part(fmodf(now_at() / 60.0f, 1), 0, 0.4f));
        glow(hx, y + h / 2, 22, with_alpha(ACC, 110));
        SOFT(1);
        heart(hx, y + h / 2 + 0.5f, 10.5f + 1.6f * beat, RGBA(18, 10, 15, 230)); heart(hx, y + h / 2 + 0.5f, 8.5f + 1.6f * beat, mix_col(ACC, RGBA(255, 255, 255, 255), 0.25f));
      }
    }
  }
  // --- what the buttons do ---
  if (up > 0.004f && aside_ > 0.004f) {
    Hint h[4];
    const int n = slide_hints(h);
    for (int j = 0; j < n; j++) {
      const float e = cv_01(up * 1.6f - j * 0.15f), bx = h[j].r.x + 21, by = h[j].r.y + 21, r = 13;
      const int on = touch_on((int)h[j].r.x, (int)h[j].r.y, (int)h[j].r.w, (int)h[j].r.h), skips = lv && h[j].kind == PB_TRI;
      const float nudge = skips && skip_told ? run(skip_told, 40) : 1; // (let go too soon: it says no, gently)
      GROUP(nudge < 1 ? sinf(nudge * 25) * 4 * (1 - nudge) : 0, 20 * (1 - e), sink(key_of(55, 2, h[j].kind), on || (skips && skip_f > 0)), bx, by, e * aside_);
      pad_badge(bx, by, r, h[j].kind, 255);
      if (skips && skip_f > 0) { ring(bx, by, r + 4, 1.8f, with_alpha(TEXT, 60)); arc(bx, by, r + 4, 1.8f, 0, skip_f, RGBA(64, 214, 160, 255)); glow(bx, by, 26, RGBA(64, 214, 160, (int)(90 * skip_f))); }
      text(bx + r + 9, by + 5, nudge < 1 || (skips && skip_f > 0) ? TEXT : with_alpha(TEXT, 225), 15, h[j].what);
    }
  }
  // --- the level's disc: in its corner, grown beside its bar, or out in the middle as it's reached ---
  if (lv) {
    const float ex = cv_mix(30, 60, up), ey = cv_mix(H - 34, H - 76, up), er = cv_mix(15, 32, up);
    const float cx = cv_mix(ex, W / 2, out), cy = cv_mix(ey, H - 122, out), r = cv_mix(er, 46, out);
    // (charged by △: the ring runs on to full; reached: it's full, then empties into the new one's)
    const float ring_ = lu < 1 ? cv_mix(1, q, cv_soft(cv_part(lu, 0.24f, 0.5f))) : q + (1 - q) * cv_soft(skip_f);
    const float flip = lu < 1 ? cv_part(lu, 0.17f, 0.32f) : 1, bu = lu < 1 ? cv_part(lu, 0.2f, 0.52f) : 1;
    if (bu > 0 && bu < 1) {
      const float e = cv_out3(bu);
      SOFT(1);
      ring(cx, cy, r + 60 * e, 2.4f * (1 - bu) + 0.3f, with_alpha(ACC, (int)(230 * (1 - bu)))); ring(cx, cy, r + 104 * e, 1.6f * (1 - bu) + 0.3f, with_alpha(TEXT, (int)(120 * (1 - bu))));
      for (int j = 0; j < 14; j++) {
        const float an = j * 0.4488f + 0.2f, d = r + 6 + e * (58 + (j * 5 % 4) * 20);
        heart(cx + cosf(an) * d * 1.25f, cy + sinf(an) * d * 0.8f + bu * bu * 26, (5 + (j % 3) * 1.8f) * (1 - 0.6f * bu), with_alpha(mix_col(ACC, j & 1 ? ACC2 : TEXT, 0.35f), (int)(245 * (1 - cv_in2(bu)))));
      }
    }
    level_disc(cx, cy, r * (lu < 1 ? 1 + 0.12f * cv_bump(cv_part(lu, 0.17f, 0.34f)) : 1 + 0.06f * skip_f), ring_, ss.st_hi[k], lvl_was, flip, (0.7f * rest + up) * aside_ + cv_01(out));
    if (lu < 1) {
      const float in_ = cv_out3(cv_part(lu, 0.24f, 0.4f)), away = 1 - cv_in2(cv_part(lu, 0.76f, 0.86f));
      char s[48]; snprintf(s, sizeof s, "Level %d", ss.st_hi[k]);
      { GROUP(0, 16 * (1 - in_), 1, 0, 0, in_ * away); title_center(W / 2, H - 42, TEXT, 27, s); }
      const float in2 = cv_out3(cv_part(lu, 0.3f, 0.46f));
      GROUP(0, 12 * (1 - in2), 1, 0, 0, in2 * away * 0.85f);
      text_center(W / 2, H - 22, TEXT, 14, k == ss.nst - 1 ? "The last one" : so.lock ? "Open in the Library now, too" : "");
    }
  }
  // (✕: the mark of what it did, in the middle, for a moment)
  if (slide_stop_at) {
    const float u = run(slide_stop_at, 44), away = cv_in2(cv_part(u, 0.5f, 1));
    if (u >= 1) slide_stop_at = 0;
    GROUP(0, 0, 0.6f + 0.4f * cv_back(cv_part(u, 0, 0.36f)) + 0.2f * away, W / 2, H / 2, cv_01(u * 7) * (1 - away));
    circle(W / 2, H / 2, 46, RGBA(0, 0, 0, 140));
    play_pause(W / 2, H / 2, slide_stop ? 1 : 0, TEXT);
  }
}
