// The full view drawn, and its buttons and touches.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// (the one `dir` on from k, as show_item goes: round at the ends, past what's locked; -1: none)
static int view_beside_k(int k, int dir) {
  for (int n = 1; n < nshown; n++) { k = ((k + dir) % nshown + nshown) % nshown; if (!is_locked(shown[k])) return k; }
  return -1;
}
static void view_beside(int i, float off, int por) {
  if (i < 0 || i >= vault.n) return;
  const LvItem *it = &vault.items[i];
  vita2d_texture *t = big_of(i);
  view_aside(t, is_video(it), it->width, it->height, t != thumb_of(i), off, por);
}
// What fills the screen around a picture (Settings): its own colours, dim, or its main colour, flat or fading to black
static void view_glow(int i, float a) {
  if (eco_on || !cfg.glow || a <= 0.01f || i < 0 || i >= vault.n) return;
  vita2d_texture *t = thumb_of(i);
  if (!t) return;
  if (cfg.glow == 1) { draw_cover(t, 0, 0, W, H, RGBA(255, 255, 255, (int)(60 * a))); return; }
  static int of[2] = {-1, -1}, last; static unsigned col[2]; // (two of them: one page and the next)
  int k = of[0] == i ? 0 : of[1] == i ? 1 : -1;
  if (k < 0) { // (the thumbnail's pixels averaged, a few of them)
    k = last = !last; of[k] = i;
    const uint8_t *d = vita2d_texture_get_datap(t);
    unsigned st = vita2d_texture_get_stride(t), tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
    unsigned long r = 0, g = 0, b = 0, n = 0;
    for (unsigned y = 0; d && y < th; y += 6) for (unsigned x = 0; x < tw; x += 6) { const uint8_t *p = d + y * st + x * 4; r += p[0]; g += p[1]; b += p[2]; n++; }
    col[k] = n ? RGBA(r / n, g / n, b / n, 255) : RGBA(0, 0, 0, 255);
  }
  const unsigned dim = mix_col(col[k], RGBA(0, 0, 0, 255), 0.45f);
  if (cfg.glow == 2) vita2d_draw_rectangle(0, 0, W, H, with_alpha(dim, (int)(255 * a)));
  else grad(0, 0, W, H, dim, (int)(255 * a), 0, 0);
}
// Another one to be shown: done as the next frame begins, so this one's drawn whole. dir: the side it comes in from
// (1: the next, from the right; 0: it's just there); vel: the finger's speed, letting go
static struct { int on, k, dir; float vel; } view_to;
static void view_go(int k, int dir, float vel) { view_to.on = 1; view_to.k = k; view_to.dir = dir; view_to.vel = vel; in.pressed = 0; in.tap = in.dbl = 0; }
// An episode here: it's not swiped past (next_up.c)
static int lib_episode(void) { if (slideshow || vk >= nshown) return 0; const LvItem *it = &vault.items[shown[vk]]; return is_video(it) && is_episode_len(it->duration > 0 ? it->duration : vid && !vid_clip && vid_item == shown[vk] ? lv_video_duration(vid) / 1000.0 : 0); }
// The show's next episode (dir 1), or the one before, among those shown: which of them, or -1. Worked out once for each that's opened
static int lib_next(int dir) {
  static unsigned of; static int at[2], n_;
  if (of != show_no || n_ != nshown) {
    of = show_no; n_ = nshown; at[0] = at[1] = -1;
    char key[96], k2[96]; int ep = 0, e2;
    const LvItem *it = &vault.items[shown[vk]];
    if (lv_show_key(it->name[0] ? it->name : it->file, 1, key, sizeof key, &ep)) {
      if (ep < 1) ep = 1;
      for (int k = 0; k < nshown; k++) {
        const LvItem *o = &vault.items[shown[k]];
        if (k == vk || !is_video(o) || !is_episode_len(o->duration) || is_locked(shown[k]) || !lv_show_key(o->name[0] ? o->name : o->file, 1, k2, sizeof k2, &e2) || strcmp(key, k2)) continue;
        if (e2 < 1) e2 = 1;
        if (e2 == ep + 1 && at[1] < 0) at[1] = k; else if (e2 == ep - 1 && at[0] < 0) at[0] = k;
      }
    }
  }
  return at[dir > 0];
}
static void lib_next_of(int dir, NextUp *n) {
  int k = lib_next(dir);
  n->by_itself = k >= 0 && dir > 0;
  if (k < 0) k = view_beside_k(vk, dir);
  if (k < 0) return;
  const LvItem *it = &vault.items[shown[k]];
  char show[120];
  const int ep = lv_show_split(it->name[0] ? it->name : it->file, show, sizeof show);
  n->can = 1;
  snprintf(n->tag, sizeof n->tag, "%s", lib_next(dir) < 0 ? dir > 0 ? "NEXT IN THE LIBRARY" : "BEFORE IT IN THE LIBRARY" : dir > 0 ? "NEXT EPISODE" : "PREVIOUS EPISODE");
  if (ep > 0) { snprintf(n->line, sizeof n->line, "Episode %d", ep); snprintf(n->show, sizeof n->show, "%s", show); }
  else { snprintf(n->line, sizeof n->line, "%.*s", (int)sizeof n->line - 1, show[0] ? show : it->file); lv_utf8_whole(n->line); snprintf(n->show, sizeof n->show, "%s", it->category ? it->category : ""); }
  n->pic = thumb_of(shown[k]); n->in = 1;
}
static int view_filmed; // (a video's picture was on the screen in the last frame)
static Touches vtouch = {&lmove, &lfly, &zoom, &pan_x, &pan_y, &tall_v, &details, &details_sp, 0, -1, 0, 0, 0, 0, 0};
static void view_gone(void) {
  view_to.on = 0;
  const int was = vk, item = shown[vk], film = view_filmed, por = lv_por;
  const Spring go = lmove.go;
  Place at = lfly.was;
  if (por) at.y += go.x; else at.x += go.x;
  show_item(view_to.k);
  if (vk == was || slideshow || !view_to.dir) return;
  lmove.go = go;
  if (film) page_keep(&lmove, &at);
  page_turned(&lmove, view_to.dir, item, por, view_to.vel);
  touch_spent(&vtouch);
}
static void draw_viewer(void) {
  if (nshown == 0) { fly_end(&lfly); screen = S_LIBRARY; return; }
  if (view_to.on) view_gone();
  film_run(!slideshow && !nu.on && !details && !vo_open && !vc_locked && nshown > 1 && !lfly.pulled && (film.on || (view_chrome.x > 0.5f && details_y < 0.05f)));
  if (!film.on && lib_reading_comic()) { if (lfly.phase == FLY_NONE && turn.kind == TURN_OWN) turn_stop(); draw_lib_comic(); return; } // (a comic's page: the comic reader)
  lc_forget(); // (on to a picture from there: its pages let go)
  if (big_lost) ask_big(shown[vk]);
  tall_fit = 0;
  LvItem *it = &vault.items[shown[vk]];
  // the player opened on the other thread, for this picture
  if (vopen_ready && !vopen_ready_web && !vid) {
    pthread_mutex_lock(&cmx);
    if (vopen_ready && !vopen_ready_web && vopen_ready_gen == vopen_gen) {
      vid = vopen_ready; vid_clip = vopen_ready_clip; vopen_ready = NULL;
      vid_item = shown[vk];
      lv_video_set_volume(vid, cfg.volume * 32768 / 100);
      if (on_still) lv_video_pause(vid, 1);
      if (!vid_clip && on_from >= 0) resume_to = on_from;
      else if (!vid_clip && !slideshow) { const int t = resume_of(it); if (t > 0 && is_episode_len(it->duration)) resume_to = (int64_t)t * 1000; else if (!is_episode_len(it->duration)) resume_to = passed_take(it->uid); }
    }
    pthread_mutex_unlock(&cmx);
  }
  // (coming out of its card, or pulled down: the Library shows behind it)
  if (lfly.phase == FLY_NONE && turn.kind == TURN_OWN) turn_stop();
  const float behind = fly_behind(&lfly);
  if (behind > 0) library_behind();
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(255 * (1 - behind) + 0.5f)));
  xfade_wanted = slideshow && so.fade;
  // the thumbnails wanted here: this one (its glow) and the filmstrip's
  {
    int want_t[20], nwt = 0;
    // (this one and the next and last always, to show at once on a swipe; the rest of the filmstrip's
    //  only while it can show: not in a slideshow, or with the controls hidden. Flicked: first where it comes to rest)
    const int strip = !slideshow && frame_no < chrome_until, runs = film.on && !film.held && film.to != vk;
    for (int d = runs ? -3 : 0; d < (strip ? 15 : 3); d++) {
      const int k = d < 0 ? film.to + d + 2 : vk + (d % 2 ? (d + 1) / 2 : -(d / 2));
      if (k >= 0 && k < nshown && !thumb_of(shown[k]) && tstate[shown[k]] != 3) want_t[nwt++] = shown[k];
    }
    if (nu.on) { const int k = lib_next(nu.dir); if (k >= 0 && nwt < COUNT(want_t) && !thumb_of(shown[k]) && tstate[shown[k]] != 3) want_t[nwt++] = shown[k]; } // (the next episode's)
    if (nwt && behind <= 0) ask_thumbs(want_t, nwt);
  }
  static int side_drag, vol_moved; // (a finger's setting the light, or the volume, along a side)
  if (!in.touching) side_drag = 0;
  const float go = page_run(&lmove, vtouch.paging && in.touching), span = page_span(lv_por);
  zoom_run(&lmove, &zoom, &pan_x, &pan_y, in.touching);
  // --- the glow: the picture's own colours, dim, filling the screen around it, going over to the next one's ---
  vita2d_texture *th_now = thumb_of(shown[vk]);
  const int beside = go == 0 || lmove.gone_at ? -1 : lmove.from > 0 && (go > 0) == (lmove.dir > 0) ? lmove.from - 1 : nshown > 1 && !slideshow ? (view_beside_k(vk, go > 0 ? -1 : 1) >= 0 ? shown[view_beside_k(vk, go > 0 ? -1 : 1)] : -1) : -1;
  {
    const float near = 1 - fminf(1, fabsf(go) / span), lit = (1 - behind) * (1 - cv_01((zoom - 1) / 0.3f));
    view_glow(shown[vk], lit * near);
    if (near < 1) view_glow(beside, lit * (1 - near));
  }
  // --- what's shown: the video's frame, else the picture (the thumbnail while it loads; in a
  //     fading slideshow, the one before until this one is ready) ---
  vita2d_texture *t = NULL;
  int is_frame = 0;
  static char vno[200]; static unsigned vno_of; // (none can play it, and why)
  if (vno_of != show_no) { vno_of = show_no; vno[0] = 0; }
  if (vid) { t = lv_video_frame(vid); is_frame = t != NULL; }
  else if (is_gif(it) && !vopen_ready && flag_get(vopen_fail_gen) == vopen_gen && !film.passing) { vgif_run(it); t = gif_play_frame(vgif); }
  const int gif_moves = t && !is_frame;
  const int blind = vc_blind(vid_clip ? NULL : vid, is_frame);
  if (vid && !vid_clip && it->path && (blind || lv_video_failed(vid) || vc_ours_now(vid))) {
    // (no picture of it comes: the same file again, played another way, while there is one)
    const int ours = vc_ours_now(vid), how = ours ? OPEN_USUAL : vc_other_way(vid);
    if (how >= 0) {
      if (lv_video_pos(vid) > 3000 || (ours && lv_video_pos(vid))) { on_from = (int64_t)lv_video_pos(vid); on_still = lv_video_paused(vid); } // (on from here)
      video_close_later(vid);
      vid = NULL; t = NULL; is_frame = 0;
      char clip[800];
      const int has_clip = how != OPEN_SYS && lv_clip_name(&vault, it, clip, sizeof clip);
      vopen_how_next = how; // (opened on the closer's thread, as any video: never on this one)
      if (how || ours || has_clip) video_open_async(how || ours ? it->path : NULL, has_clip ? clip : NULL, vc_loops(1));
      else { vopen_how_next = 0; video_open_cancel(); vopen_fail_gen = vopen_gen; }
    }
  }
  vc_frame = is_frame ? t : NULL; if (is_frame) { vc_fw = lv_video_width(vid); vc_fh = lv_video_height(vid); vs_feed(vid, t, vc_fw, vc_fh); }
  if (vid) vs_whose(vid, vid_clip || vid_item < 0 || vid_item >= vault.n || cache_broken ? 0 : loop_name(0, vid_item), lv_key(&vault));
  int no_open = is_video(it) && !vid && !vopen_ready && flag_get(vopen_fail_gen) == vopen_gen; // (no player takes it: said, not a spinner for good)
  if (vid && is_frame) anew_left = 0;
  if (no_open && anew_left) { if (now_at() - anew_at > 60) { anew_left--; anew_at = now_at(); view_open(it); } no_open = 0; }
  if (no_open && !vno[0]) vc_cant(vno, sizeof vno, "");
  if (!t) t = film.passing ? big_of(shown[vk]) : big_item == shown[vk] ? big_tex : NULL;
  if (!t && xfade_wanted && big_tex && big_item >= 0 && !vid) t = big_tex;
  if (!t) t = th_now;
  if (t && is_frame && (lv_video_width(vid) < 1 || lv_video_height(vid) < 1)) t = th_now, is_frame = 0; // (no size yet)
  if (t && (vita2d_texture_get_width(t) < 1 || vita2d_texture_get_height(t) < 1)) t = NULL;
  view_filmed = is_frame || (gif_moves && vgif);
  float avail_h = H - details_y * 300;
  // the slide's motion (pictures in a slideshow): a slow pan, a slow zoom, or breathing. It begins as the picture
  // itself is there; until then its thumbnail waits where it begins, or the slide before drifts to rest
  const int own = t && t == big_tex && big_item == shown[vk], before = slideshow && t && !is_frame && t == big_tex && !own, moves = slideshow && so.motion && !is_video(it) && !is_gif(it);
  if (slideshow) slide_run(own || is_frame || gif_moves || (big_failed && vgif_asked != 2) || no_open || !it->path);
  float ms = 1, mdx = 0, mdy = 0;
  if (moves) {
    const float p = own ? cv_01(slide_t / (slide_len * 60)) : 0, e = cv_soft(p);
    if (so.motion == 1) { ms = 1.08f; mdx = mo_x * W * 0.03f * (1 - 2 * e); mdy = mo_y * H * 0.02f * (1 - 2 * e); }
    else if (so.motion == 2) { ms = 1 + 0.12f * (1 - (1 - p) * (1 - p)); mdx = mo_x * W * 0.02f * p; mdy = mo_y * H * 0.02f * p; }
    else ms = 1 + 0.015f * (1 - cosf((own ? slide_t : 0) * 6.2832f / 252));
  }
  // (the picture before, fading out under this one, still drifting the way it was)
  float fade = 1;
  static Place was_then, go_on; static unsigned go_of; // (this one's place in the frame before the last; the slide before, going on alone)
  Place by = {lfly.was.x - was_then.x, lfly.was.y - was_then.y, lfly.was.w - was_then.w, lfly.was.h - was_then.h, 0, 0}; // (how it moves)
  if (hypotf(by.x, by.y) > 3 || fabsf(by.w) > 3) by = (Place){0};
  if (before && go_of != show_no) { go_of = show_no; go_on = by; }
  if (fade_tex) {
    static unsigned fading; static Place f_at, f_by;
    if (fading != fade_at) { fading = fade_at; f_at = lfly.was; f_by = by; }
    fade = cv_soft(run(fade_at, 40));
    if (fade >= 1 || !slideshow) { release_tex(fade_tex); fade_tex = NULL; fade = 1; }
    else if (f_at.w > 1) {
      f_at.x += f_by.x * ft; f_at.y += f_by.y * ft; f_at.w += f_by.w * ft; f_at.h += f_by.h * ft;
      draw_place(fade_tex, vita2d_texture_get_width(fade_tex), vita2d_texture_get_height(fade_tex), &f_at, 0, RGBA(255, 255, 255, (int)(255 * (1 - fade * fade * fade))));
    }
  }
  was_then = lfly.was;
  // (how it's shown: Viewing's size and orientation, for a video or a picture)
  view_tall = it->height > it->width * 1.15f;
  if (vid && lv_video_width(vid) > 0) view_tall = lv_video_height(vid) > lv_video_width(vid) * 1.15f; // (a video: its own frames' shape)
  else if ((it->width < 1 || it->height < 1) && th_now) view_tall = vita2d_texture_get_height(th_now) > vita2d_texture_get_width(th_now) * 1.15f; // (size not known yet: its thumbnail's)
  int isv = is_video(it), por = view_portrait(isv) && !view_long(isv, it->width, it->height);
  lv_por = por; lv_mx = lv_my = 0;
  lv_aw = por ? avail_h : W; lv_ah = por ? W : avail_h;
  // (the ones beside it, while it's off its place)
  if (go != 0 && !slideshow) {
    const int back = go > 0 ? -1 : 1; // (the side that shows)
    if (!page_screen(&lmove)) view_beside(beside, go + back * span, por);
    if (fabsf(go) > span - 1 && beside >= 0) { int k2 = view_beside_k(vk, back); if (k2 >= 0) k2 = view_beside_k(k2, back); if (k2 >= 0) view_beside(shown[k2], go + 2 * back * span, por); }
  }
  if (t) {
    float tw = is_frame ? lv_video_width(vid) : vita2d_texture_get_width(t);
    float th = is_frame ? lv_video_height(vid) : vita2d_texture_get_height(t);
    const float all_w = tw, all_h = th;
    const int cut = !is_frame && t == th_now && view_cut(isv, &tw, &th, it->width, it->height);
    // (a tall page, fitted: the screen's width, scrolled down; the thumbnail, cropped, stays whole meanwhile)
    tall_fit = !por && view_mode(isv) == VF_FIT && !is_frame && t != th_now && th > tw * 2.2f;
    float sx, sy;
    if (tall_fit) sx = sy = W / tw;
    else view_fit(view_mode(isv), tw, th, is_frame ? tw : it->width, is_frame ? th : it->height, lv_aw, lv_ah, &sx, &sy);
    sx *= zoom * ms; sy *= zoom * ms;
    float dw = tw * sx, dh = th * sy;
    const float here = tall_fit ? 1 : page_here(&lmove, shown[vk], t != th_now); // (coming up over its thumbnail)
    // (the way round changed: it turns a quarter, growing or shrinking to its new fit)
    if (lmove.whose != shown[vk] + 1 || go != 0) lmove.turn = (Spring){por, 0};
    const float turned = spring(&lmove.turn, por, 0.28f, 0.9f, 0.002f);
    const int still = lfly.phase == FLY_NONE && turned == por && fade >= 1;
    if (!is_frame && !slideshow && !tall_fit && still && !film.passing) {
      t = big_exact(t, dw, dh);
      tw = vita2d_texture_get_width(t); th = vita2d_texture_get_height(t); sx = dw / tw; sy = dh / th;
    }
    if (!moves && own_size(tw, th, dw, dh)) { sx = sy = 1; dw = tw; dh = th; } // (each of its pixels one of the screen's)
    // keep a zoomed (or bigger than the screen) picture's edges on screen
    float mx = fmaxf(0, (dw - lv_aw) / 2), my = fmaxf(0, (dh - lv_ah) / 2);
    lv_mx = mx; lv_my = my;
    if (tall_fit && tall_top) { pan_y = my; tall_top = 0; }
    if (tall_fit) { pan_y += tall_v * ft; tall_v *= decay(0.93f); if (fabsf(tall_v) < 0.3f) tall_v = 0; else live(); tall_my = my; }
    pan_x = fminf(mx, fmaxf(-mx, pan_x));
    pan_y = fminf(my, fmaxf(-my, pan_y));
    // (its box, about its middle: across the screen, or lengthwise with it turned)
    Place p = {(W - dw) / 2 + pan_x + mdx, (avail_h - dh) / 2 + pan_y + mdy, dw, dh, 0, sx / sy};
    if (!moves && sx == 1 && sy == 1) { p.x = roundf(p.x); p.y = roundf(p.y); }
    if (por) { p.x = W / 2.0f - (pan_y + mdy) - dw / 2; p.y = avail_h / 2 + pan_x + mdx - dh / 2; p.turn = 1; }
    if (turned != por) { // (between the two ways round: from the one's size to the other's)
      const float sL = fminf(W / tw, avail_h / th), sP = fminf(avail_h / tw, W / th), sc = sL + (sP - sL) * cv_01(turned);
      p = (Place){(W - tw * sc) / 2, (avail_h - th * sc) / 2, tw * sc, th * sc, turned, 1};
    }
    if (before && lfly.was.w > 1) { // (the slide before: from where it was, slower and slower)
      p = lfly.was;
      p.x += go_on.x * ft; p.y += go_on.y * ft; p.w += go_on.w * ft; p.h += go_on.h * ft;
      const float d = decay(0.97f); go_on.x *= d; go_on.y *= d; go_on.w *= d; go_on.h *= d;
    }
    if (cut) p.q = 1;
    GROUP(por ? 0 : go, por ? go : 0, 1, 0, 0, 1);
    const float cover = fly_place(&lfly, &p);
    if (lfly.phase && p.turn < 0.02f && lfly.py.x > 0) glow_box(p.x, p.y + 4, p.w, p.h, 6, 20, RGBA(0, 0, 0, 110));
    if (here < 1 && th_now) { // (its thumbnail, under it)
      const float ow = vita2d_texture_get_width(th_now), oh = vita2d_texture_get_height(th_now);
      Place u = p; u.q = 1; // (filling its place: what's of another shape is cut, not squeezed)
      draw_place(th_now, ow, oh, &u, 1, 0xFFFFFFFFu);
    }
    const unsigned tint = RGBA(255, 255, 255, (int)(255 * fminf(fade, here) + 0.5f));
    if (cut) draw_place(t, all_w, all_h, &p, 1, tint);
    else if (!still || cover > 0 || lfly.phase || moves || before) draw_place(t, tw, th, &p, cover, tint);
    else if (is_frame && tint == 0xFFFFFFFFu) view_film(vid, t, por, tw, th, por ? pan_x + mdx : p.x, por ? pan_y + mdy : p.y, sx, sy, avail_h);
    else if (por) view_draw(t, 1, tw, th, pan_x + mdx, pan_y + mdy, sx, sy, avail_h, tint);
    else vita2d_draw_texture_tint_part_scale(t, p.x, p.y, 0, 0, tw, th, sx, sy, tint);
  } else {
    lfly.phase = FLY_NONE; lfly.was = (Place){0};
    if (film.passing) { // (its preview's still to come: its shape)
      float sx, sy;
      view_fit(VF_FIT, it->width > 0 ? it->width : 3, it->height > 0 ? it->height : 4, 0, 0, W, avail_h, &sx, &sy);
      const float w = (it->width > 0 ? it->width : 3) * sx, h = (it->height > 0 ? it->height : 4) * sy;
      rrect(roundf((W - w) / 2), roundf((avail_h - h) / 2), roundf(w), roundf(h), 0, with_alpha(SURF2, 90));
    }
    else if (no_open || (big_failed && !is_video(it))) text_center(W / 2, avail_h / 2, DIM, 18, !it->path ? "This file isn't on the memory card" : no_open ? vno : "This file can't be shown on the Vita");
    else spinner(W / 2, avail_h / 2, 24);
  }
  if (vid && !vid_clip && vc_dim > 0.01f) vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(255 * vc_dim))); // (dimmed by a drag on the left)
  if (t && (!it->path || no_open)) // (over the filmstrip, while that's there)
    text_center(W / 2, avail_h - 30 - (nshown > 1 && !slideshow ? 72 * cv_01(view_chrome.x) * cv_01(1 - details_y * 4) : 0), ACC2, 16, it->path ? vno : "This file isn't on the memory card (only its thumbnail)");
  // (the full picture, or the video, still on its way: a small spinner in the corner)
  // (only once it's been a moment: one that's there at once never shows it)
  static unsigned waits_from;
  if (film.passing || !(t && ((!vid && !is_video(it) && !is_gif(it) && big_item != shown[vk] && !big_failed) || ((is_video(it) || is_gif(it)) && !vid && !vopen_ready && (flag_get(vopen_fail_gen) != vopen_gen || vgif_asked == 2))))) waits_from = 0;
  else {
    if (!waits_from) waits_from = now_at() + (slideshow ? 90 : 14); // (a slide: the one before stays meanwhile)
    const float u = run(waits_from, 12), y = slideshow ? H - 120 : H - 34;
    if (u > 0) { GROUP(0, 0, 0.7f + 0.3f * u, W - 34, y, u); spinner(W - 34, y, 12); }
  }
  // (a video saved without its length (the site didn't say): written once the player knows it, so its
  //  card shows it, not 0:00)
  if (vid && !vid_clip && vid_item >= 0 && vid_item < vault.n && vault.items[vid_item].duration <= 0 && lv_video_duration(vid) > 0 && lock_now(&vmx)) {
    char ds[32]; lv_num_or_empty(round(lv_video_duration(vid) / 100.0) / 10.0, ds, sizeof ds);
    if (lv_item_set(&vault, vid_item, "duration", ds) == 0) edited();
    pthread_mutex_unlock(&vmx);
  }
  if (vid && !vid_clip && resume_to >= 0 && lv_video_duration(vid) > 0) {
    lv_video_seek(vid, resume_to);
    if (on_from >= 0) { on_from = -1; on_still = 0; } // (the same one, on from where it was: nothing to say)
    else resumed_say(resume_to);
    resume_to = -1;
  }
  resumed_draw(vid_clip ? NULL : vid); // (just carried on: from where, and to start it over)
  // (an episode whose next one is here too: it's gone on to at the end, and doesn't go round while that's being counted)
  { static uint64_t of; static int held;
    const uint64_t id = vid && !vid_clip ? lv_video_id(vid) : 0; const int hold = id && nu_counting();
    if (of != id) { of = id; held = 0; }
    if (hold != held) { held = hold; lv_video_set_loop(vid, hold ? 0 : vc_loops(1)); } }
  if (vid && !vid_clip && !slideshow && !nu_counting() && vc_loops(1) && lv_video_ended(vid) && !lv_video_paused(vid)) lv_video_seek(vid, 0); // (told to go round once it had ended)
  if (vid && vid_clip && is_video(it)) text_center(W / 2, 30, with_alpha(TEXT, 200), 15, "Preview clip: the Vita can't play this video's own file");

  // (the one shown is here: the next picture decoded ahead, kept for when it's swiped to)
  // (and then the one before it: swiping back is at once too. The two kept are those either side; the
  //  way it was last swiped asked first. Looked at every other frame, not every tenth: the next one
  //  starts decoding as soon as this one's in)
  bigc_near[0] = vk > 0 && vk <= nshown ? shown[vk - 1] : -1; bigc_near[1] = vk + 1 < nshown ? shown[vk + 1] : -1;
  if (slideshow) { // (the next slide, whichever it is, decoded ahead once this one's in: it shows at once when due)
    int nk = slide_next_k();
    bigc_near[0] = -1; bigc_near[1] = nk >= 0 ? shown[nk] : -1;
    if (nk >= 0 && big_item == shown[vk] && big_pref_item < 0 && !vid && (drawn_no & 1) == 0) big_ahead(shown[nk]);
  }
  if (big_item == shown[vk] && big_pref_item < 0 && !film.on && !fine_busy(&vfine) && !vid && zoom < 1.01f && !slideshow && (drawn_no & 1) == 0) {
    static int last_vk = -1, back_dir;
    if (last_vk >= 0 && vk != last_vk) back_dir = vk < last_vk;
    last_vk = vk;
    for (int pass = 0; pass < 2; pass++) {
      int j = (pass == 0) != back_dir ? vk + 1 : vk - 1;
      if (j < 0 || j >= nshown) continue;
      if (bigc_item[0] == shown[j] || bigc_item[1] == shown[j] || shown[j] == big_pref_bad) continue;
      big_ahead(shown[j]);
      break;
    }
  }
  if (vo_open) { draw_view_options(); return; } // (Viewing: its panel over the picture)
  // --- touch: swipe for the next one, pinch to zoom, drag when zoomed, tap for the controls ---
  // (a finger that went down on the video's bar or its volume: theirs alone, the picture stays put)
  // (locked: touches do nothing; the padlock shows while one is down, and held a second it opens)
  if (vc_locked && !(vid && !vid_clip)) vc_locked = 0;
  if (vc_locked) {
    static unsigned hold_from;
    if (in.touching) {
      vc_lock_seen = frame_no;
      if (hypotf(in.tx - VC_LOCK_X, in.ty - VC_LOCK_Y) < 30) { if (!hold_from) hold_from = frame_no; if (frame_no - hold_from > 60) { vc_locked = 0; hold_from = 0; sfx_toggle(0); say("Unlocked"); chrome_until = frame_no + 360; } }
      else hold_from = 0;
    } else hold_from = 0;
    if (vc_locked && frame_no - vc_lock_seen < 120) {
      const float hf = follow_from(key_of(17, 1, 1), 0, hold_from ? fminf(1, (frame_no - hold_from) / 60.0f) : 0, 0.5f);
      static unsigned lock_seen, lock_at;
      if (fresh(&lock_seen)) lock_at = now_at();
      const float la = fminf(cv_out2(run(lock_at, 10)), 1 - cv_in2(run(vc_lock_seen + 104, 16)));
      GROUP(0, 0, (0.8f + 0.2f * la) * (1 + 0.06f * hf), VC_LOCK_X, VC_LOCK_Y, la);
      circle(VC_LOCK_X, VC_LOCK_Y, 22, RGBA(0, 0, 0, 170));
      arc(VC_LOCK_X, VC_LOCK_Y, 24, 2, 0, hf, ACC);
      padlock(VC_LOCK_X, VC_LOCK_Y - 1, 0, TEXT);
      text(VC_LOCK_X + 32, VC_LOCK_Y + 5, DIM, 13, "Hold to unlock");
    }
    in.touching = 0; in.tap = 0; in.dbl = 0; in.flicked = 0; in.moved = 0;
  }
  // (a video: up and down on its left third darkens or brightens it; on its right third, the volume)
  const int fast = vc_fast_hold(vid, !nu.on && frame_no >= chrome_until && !slideshow && details_y < 0.05f && zoom < 1.01f && go == 0 && !lfly.phase && !film.on && !side_drag);
  static unsigned side_at;
  if (vid && !vid_clip && in.touching && !fast && !film.held && zoom < 1.01f && !lv_por && details_y < 0.05f) {
    float mdy = in.ty - in.down_y, mdx = in.tx - in.down_x;
    if (!side_drag && (in.down_x < W / 3 || in.down_x > W * 2 / 3) && in.down_y > 130 && in.down_y < VC_BAR_Y - 60 && fabsf(mdy) > 14 && fabsf(mdy) > fabsf(mdx) * 1.5f) side_drag = in.down_x < W / 3 ? 1 : 2;
    if (side_drag == 1) vc_dim = fminf(0.7f, fmaxf(0, vc_dim + in.drag_dy / 360.0f));
    if (side_drag == 2) { cfg.volume = (int)fminf(100, fmaxf(0, cfg.volume - in.drag_dy / 3.0f)); lv_video_set_volume(vid, cfg.volume * 32768 / 100); }
    if (side_drag) side_at = now_at();
    if (side_drag == 2) vol_moved = 1;
  } else if (!in.touching && vol_moved) { cfg_save(); vol_moved = 0; }
  if (side_at && frame_no - side_at < 54 && vid) { // (its level, a tall pill at that side)
    static int last_side; if (side_drag) last_side = side_drag;
    int sd = last_side;
    static unsigned pill_seen, pill_at;
    if (fresh(&pill_seen)) pill_at = now_at();
    const float up = cv_back(run(pill_at, 14)), al = 1 - cv_in2(frame_no - side_at > 38 ? run(side_at + 38, 16) : 0);
    const float lv = follow(key_of(17, sd, 2), sd == 1 ? 1 - vc_dim / 0.7f : cfg.volume / 100.0f);
    GROUP((1 - up * al) * (sd == 1 ? -44 : 44), 0, 1, 0, 0, fminf(1, up) * al);
    float px = sd == 1 ? 60 : W - 60, py = H / 2 - 90, pw = 36, ph = 180;
    rrect_round(px - pw / 2, py, pw, ph, 18, RGBA(0, 0, 0, 170));
    { const float lh = fmaxf(10, (ph - 8) * lv); rrect_round(px - pw / 2 + 4, py + ph - 4 - lh, pw - 8, lh, fminf(14, lh / 2), with_alpha(sd == 1 ? TEXT : ACC, 230)); }
    if (sd == 1) { circle(px, py + ph + 22, 5 + lv, TEXT); for (int r2 = 0; r2 < 8; r2++) { float an = r2 * 0.785f + lv * 1.5f, rr = 9 + 3 * lv; circle(px + cosf(an) * rr, py + ph + 22 + sinf(an) * rr, 1.6f, TEXT); } } // (a sun, its rays out as it brightens)
    else text_center((int)px, (int)(py + ph + 30), ACC, 20, "\u266a");
  }
  const int player = vid && !vid_clip && !slideshow; // (a video's own controls are there for it; a slide has the slideshow's)
  const int epi = lib_episode();
  const int mine = !fast && !nu_held() && !side_drag && !film.held && !(player && vctl_owns_touch(frame_no < chrome_until || lv_video_paused(vid))); // (else the side's, the strip's or the controls': they stay while it's held)
  if (fast) vtouch.paging = 0;
  else if (!mine) { vtouch.paging = 0; chrome_until = frame_no + 360; }
  else if (!(in.touching && details_y > 0.5f && dial_held(W - 105, H - 208, 62))) {
    float vel;
    const int held = lfly.pulled;
    const int what = view_touch(&vtouch, &(ViewNow){lv_por, tall_fit, epi ? -1 : nshown > 1 && !slideshow, !slideshow && !tall_fit, !slideshow, lv_aw, lv_ah, lv_mx, lv_my}, &vel);
    if (lfly.pulled && !held) lfly.id = view_home(); // (its card brought into sight behind it, as it's first seen)
    if (what == T_HOME) { view_leave(); return; }
    if (what != T_NONE && slideshow) { sfx(SFX_TICK); slide_go(what == T_NEXT ? 1 : -1); }
    else if (what != T_NONE) { sfx(SFX_TICK); view_go(what == T_NEXT ? vk + 1 : vk - 1, what == T_NEXT ? 1 : -1, vel); }
  }
  int64_t vseek = INT64_MIN;
  int quiet = 0; // (a double tap's skip: the controls stay as they are)
  if (vc_tap_due() && player) chrome_until = frame_no < chrome_until ? frame_no : frame_no + 240;
  // (the slideshow's own buttons, on the screen: each as its button on the pad)
  const unsigned slid = slideshow && (in.tap || in.dbl) && details_y < 0.5f && frame_no < chrome_until ? slide_tapped() : 0;
  if (slid == SCE_CTRL_TRIANGLE && ss.on) { if (level_skip()) slide_go(0); }
  else if (slid) in.pressed |= slid;
  else if (in.dbl && vid && !vid_clip && details_y < 0.5f && vctl_dbl_side(in.tap_x)) {
    // (a double tap at a side of a video: ten seconds back or on)
    int s = vctl_dbl_side(in.tap_x);
    vseek = lv_video_bar(vid) + s * 10000;
    vflash(s);
    quiet = frame_no >= chrome_until;
  }
  else if (in.dbl && cfg.dbltap && details_y < 0.5f) { sfx(SFX_DONE); char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = frame_no ? frame_no : 1; heart_at = frame_no ? frame_no : 1; }
  else if (in.dbl) { float ox, oy; view_tap_off(lv_por, lv_aw, lv_ah, &ox, &oy); if (zoom > 1.5f) zoom_go(&lmove, zoom, pan_x, pan_y, 1, 0, 0); else zoom_go(&lmove, zoom, pan_x, pan_y, 2.5f, ox * 1.5f, oy * 1.5f); }
  else if (in.tap && details_y < 0.5f) {
    int chrome_on = frame_no < chrome_until || (player && lv_video_paused(vid));
    if (player && chrome_on && vctl_tap(vid, in.tap_x, in.tap_y, &vseek)) chrome_until = frame_no + 360;
    else if (frame_no < chrome_until && res_info_tap()) chrome_until = frame_no + 1200; // (the controls stay while it's read)
    else if (frame_no < chrome_until && fv_back_hit()) { view_leave(); return; }
    else if (frame_no < chrome_until && in.tap_x > W - 70 && in.tap_y < 60) { details = 1; }
    else if (frame_no < chrome_until && view_btn_hit(is_video(it), VH_VIEW_RX)) { view_options_open(is_video(it)); return; }
    else if (frame_no < chrome_until && hypotf(in.tap_x - VH_HEART_X, in.tap_y - VH_HEART_Y) < 32) { char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = frame_no ? frame_no : 1; sfx(SFX_DONE); }
    else if (frame_no < chrome_until && !slideshow && nshown > 1 && in.tap_y > H - 90 - (vid && !vid_clip ? 118 : 0) && in.tap_y < H - (vid && !vid_clip ? 118 : 0)) {} // (the filmstrip's)
    else if (player && vctl_dbl_side(in.tap_x)) vc_tap_wait();
    else chrome_until = frame_no < chrome_until ? frame_no : frame_no + 240;
  }

  // (a swipe across the rear touchpad: the next or the one before)
  {
    static float back_sw;
    if (in.back_on) back_sw += in.bdx; else back_sw = 0;
    if (back_sw < -160 || back_sw > 160) { int dir = back_sw < 0 ? 1 : -1; back_sw = 0; sfx(SFX_TICK); if (slideshow) slide_go(dir); else if (!epi) view_go(vk + dir, dir, 0); }
  }
  // --- buttons ---
  // (a video: ←→ ten seconds back or on; L / R the next or the one before; an episode's only ask, next_up.c)
  const int skips = player && !details && zoom < 1.01f && lv_video_duration(vid) > 0;
  { const int s = skips ? vc_pad_skip() : 0; if (s) { vseek = lv_video_bar(vid) + s * 10000; vflash(s); } }
  unsigned next_b = details || skips ? SCE_CTRL_RTRIGGER : (SCE_CTRL_RIGHT | SCE_CTRL_RTRIGGER);
  unsigned prev_b = details || skips ? SCE_CTRL_LTRIGGER : (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER);
  if (epi || nu.of) {
    const int ask = !epi || details ? 0 : (in.pressed & next_b) && !(in.now & SCE_CTRL_LTRIGGER) ? 1 : (in.pressed & prev_b) && !(in.now & SCE_CTRL_RTRIGGER) ? -1 : 0;
    if (epi) in.pressed &= ~(next_b | prev_b);
    const int to = next_up(player ? vid : NULL, epi ? show_no | 1u << 31 : 0, ask, 0, lib_next_of);
    if (to) { const int k = lib_next(to), k2 = k >= 0 ? k : view_beside_k(vk, to); if (k2 >= 0) view_go(k2, to, 0); }
  }
  if ((in.pressed & next_b) && !(in.now & SCE_CTRL_LTRIGGER)) { sfx(SFX_TICK); if (slideshow) slide_go(1); else view_go(vk + 1, 1, 0); }
  if ((in.pressed & prev_b) && !(in.now & SCE_CTRL_RTRIGGER)) { sfx(SFX_TICK); if (slideshow) slide_go(-1); else view_go(vk - 1, -1, 0); }
  if (!epi && !details && zoom < 1.01f && !(in.now & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER))) { // (the left stick across: the same)
    const int st = stick_step_past(view_dx(lv_por, in.lx, in.ly), view_dy(lv_por, in.lx, in.ly), pan_x, vid && !vid_clip ? 0 : lv_mx);
    if (st) { sfx(SFX_TICK); if (slideshow) slide_go(st); else view_go(vk + st, st, 0); }
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { if (details) details = 0; else { view_leave(); return; } }
  if (slideshow && ss.on && !details) { // (△ held: the next level; its details are under the i)
    if (in.pressed & SCE_CTRL_TRIANGLE) chrome_until = frame_no + 240;
    if (skip_run()) slide_go(0);
  }
  else if (in.pressed & SCE_CTRL_TRIANGLE) { sfx(details ? SFX_CLOSE : SFX_OPEN); details = !details; }
  if (in.pressed & SCE_CTRL_SQUARE) { sfx(SFX_DONE); char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = heart_at = frame_no ? frame_no : 1; chrome_until = frame_no + 240; } // (the big heart, as a double tap shows)
  if (in.pressed & SCE_CTRL_START) {
    // (a slideshow goes through its own list: from here, if this one's in it, else from its start)
    if (!slideshow && !show_pool) { int was = shown[vk], k = show_pool_on(was); if (!nshown) { show_pool = 0; refilter(); say("No pictures, GIFs or short clips to show"); return; } if (shown[k] != was) { show_item(k); } else vk = k; }
    slideshow = !slideshow; slide_begin();
    if (slideshow) chrome_until = frame_no + 300; else { if (vid && lv_video_paused(vid)) lv_video_pause(vid, 0); say("Slideshow stopped"); }
  }
  if ((in.pressed & SCE_CTRL_CROSS) && !details) {
    if (slideshow) slide_pause();
    else if (vid && !vid_clip) vc_play_flip(vid);
    else if (zoom > 1.5f) zoom_go(&lmove, zoom, pan_x, pan_y, 1, 0, 0);
    else zoom_go(&lmove, zoom, pan_x, pan_y, 2.5f, 0, 0);
  }
  if (vid && !vid_clip && !details) {
    // ↑ faster (2×, 4×, back); ↓ round and round, or not
    if (in.pressed & SCE_CTRL_UP) {
      vc_faster(vid);
    }
    if ((in.pressed & SCE_CTRL_DOWN) && player) { vc_loop_flip(vid, 1); chrome_until = frame_no + 360; }
    if (vctl_stick(vid)) chrome_until = frame_no + 240; // (the right stick: along it)
  } else if (!vid && !details && !tall_fit && zoom < 1.01f && (in.pressed & SCE_CTRL_UP)) {
    view_options_open(0); return; // (↑ on a picture: Viewing)
  } else if (zoom > 1.01f || (!tall_fit && (lv_mx > 1 || lv_my > 1))) {
    pan_x -= view_dx(lv_por, in.lx, in.ly) * 12 * ft; pan_y -= view_dy(lv_por, in.lx, in.ly) * 12 * ft;
  } else if (tall_fit && !details) {
    // a tall page: the stick scrolls, ↑↓ a screenful (↓ at its foot: the next page)
    pan_y -= in.ly * 16 * ft;
    if (in.pressed & SCE_CTRL_UP) tall_v = 22;
    if (in.pressed & SCE_CTRL_DOWN) { if (pan_y <= -tall_my + 2) { sfx(SFX_TICK); view_go(vk + 1, 1, 0); } else tall_v = -22; }
  }
  if (in.now & SCE_CTRL_RTRIGGER && in.ly) { zoom = fminf(6, fmaxf(1, zoom - in.ly * 0.05f * ft)); lmove.zooming = 0; }

  // --- the slideshow moves on by itself: pictures after the interval, clips when they've been round ---
  if (slideshow && !view_to.on && go == 0 && !slide_waits() && slide_part() >= 1) slide_go(0);
  // (a double tap's heart)
  if (heart_at && frame_no - heart_at < 50) {
    const float u = run(heart_at, 50), a = 1 - cv_in2(cv_part(u, 0.45f, 1)), e = cv_out3(cv_part(u, 0.04f, 0.8f));
    SOFT(1);
    heart(W / 2, H / 2 - 10 * cv_in2(u), 38 * cv_back(cv_part(u, 0, 0.36f)) * (1 + 0.14f * cv_in2(u)), with_alpha(ACC, (int)(235 * a)));
    for (int k = 0; k < 12; k++) { // (small hearts bursting out of it, two colours, each its own way, sinking as they go)
      const float an = k * 0.5236f + 0.2f, d = 26 + e * (84 + (k * 7 % 5) * 13);
      heart(W / 2 + cosf(an) * d, H / 2 + sinf(an) * d - e * 22 + u * u * 40, (5 + (k % 3) * 2) * (1 - 0.5f * u), with_alpha(mix_col(ACC, k & 1 ? ACC2 : TEXT, 0.3f), (int)(230 * a)));
    }
  } else heart_at = 0;

  if (vseek != INT64_MIN && vid && !vid_clip) { lv_video_seek(vid, vseek < 0 ? 0 : vseek); if (!quiet) chrome_until = frame_no + 300; }
  // --- the controls on top: in from the screen's edges, and away to them again ---
  const int landing = lfly.phase == FLY_HELD || (lfly.phase == FLY_OUT && lfly.u.x < 0.8f);
  const int show = (frame_no < chrome_until || details || (player && lv_video_paused(vid))) && !landing;
  const float cu = spring(&view_chrome, show, show ? 0.36f : 0.25f, 1, 0.004f), off = 1 - cu;
  const int chrome = cu > 0.01f;
  if (chrome) {
    const int a = 240;
    { GROUP(0, 0, 1, 0, 0, cu); grad(0, 0, W, 64, RGBA(0, 0, 0, 255), 64 * a / 400, 0, 0); }
    GROUP(0, -26 * off, 1, 0, 0, cu);
    // back
    fv_back_draw(a);
    res_rel = !cfg.wfull; res_badge(it->width, it->height, a); res_rel = 0; // (its rank: by its resolution when saves are originals; else against the vault's biggest)
    if (!slideshow || (!ss.on && !cfg.shuffle)) { // (in no order: nothing to say)
      char pos[48];
      snprintf(pos, sizeof pos, "%d of %d", vk + 1, nshown);
      roll_text(key_of(20, 1, 1), W / 2, 36, with_alpha(TEXT, a), 17, pos, 0.5f);
    }
    // heart and details
    view_btn_draw(is_video(it), a, VH_VIEW_RX);
    { // (the heart: how many times, and a pop with a +1 rising when it's given another)
      static int last_n = -1, last_it = -1; static unsigned pop_at_;
      int nl = lv_likes_of(&vault, it);
      if (last_it == vk && nl > last_n && last_n >= 0) { pop_at_ = now_at(); beat_at = pop_at_; }
      last_it = vk; last_n = nl;
      const float pu = run(pop_at_, 34), sc = pu < 1 ? pop_sc_at(pop_at_) : 1;
      if (pu >= 1) pop_at_ = 0;
      // (a big round glass button of its own: rose when it has hearts, its count in a little pill)
      const float hx = VH_HEART_X, hy = VH_HEART_Y, hr = 25;
      const float rose = follow_from(key_of(20, 2, vk & 1), nl != 0, nl != 0, 0.3f);
      {
        GROUP(0, 0, sink(key_of(19, 2, 1), in.touching && !in.moved && hypotf(in.down_x - hx, in.down_y - hy) < 32) * (1 + (sc - 1) * 0.5f), hx, hy, 1);
        circle(hx, hy + 3, hr + 1, RGBA(0, 0, 0, a / 3));
        circle(hx, hy, hr, mix_col4(with_alpha(mix_col(SURF2, ACC, 0.2f), a * 200 / 255), with_alpha(mix_col(ACC, RGBA(255, 90, 140, 255), 0.5f), a), rose));
        gloss(hx, hy, hr, RGBA(255, 255, 255, a / 3));
        SOFT(pu < 1);
        heart(hx, hy + 1, 11 * (1 + (sc - 1) * 1.6f), with_alpha(mix_col(TEXT, RGBA(255, 255, 255, 255), rose), a));
      }
      if (pu < 1) { // (small hearts bursting from the button)
        const float e = cv_out3(pu * 1.3f);
        SOFT(1);
        for (int k = 0; k < 8; k++) { float an = k * 0.785f + 0.4f, d = hr + 4 + e * (26 + (k & 1) * 12); heart(hx + cosf(an) * d, hy + sinf(an) * d + pu * pu * 12, 4.5f * (1 - 0.6f * pu), with_alpha(mix_col(ACC, TEXT, (k & 1) * 0.4f), (int)(a * (1 - cv_in2(pu))))); }
      }
      if (nl > 0) { // (its count: a small pill under it; a new number rolls up into it, the old one up and out)
        char nb[12]; snprintf(nb, sizeof nb, "%d", nl); int pw = text_w(11, nb) + 12;
        rrect(hx - pw / 2.0f, hy + 15, pw, 18, 9, RGBA(0, 0, 0, a * 2 / 3));
        roll_text(key_of(20, 3, 1), hx, hy + 28, with_alpha(TEXT, a), 11, nb, 0.5f);
      } // (its count: a small pill under it, clear of its neighbours)
      if (pu < 1) { SOFT(1); text_center(hx, hy - 30 - 24 * cv_out2(pu), with_alpha(ACC, (int)(255 * (1 - cv_in2(pu)))), 16, "+1"); }
    }
    {
      GROUP(0, 0, sink(key_of(19, 3, 1), in.touching && !in.moved && in.down_x > W - 70 && in.down_y < 60), W - 38, 30, 1);
      circle(W - 38, 30, 13, with_alpha(TEXT, a));
      circle(W - 38, 30, 11, RGBA(0, 0, 0, a));
      text_center(W - 38, 36, with_alpha(TEXT, a), 15, "i");
    }
  }
  const float vcu = cu * cv_01(1 - details_y * 2) * follow_from(key_of(20, 4, 1), 0, !film.on, 0.3f); // (a video's own controls: not under its details, nor while the strip's on the move)
  subs_look(player && vid ? it->source : NULL, "");
  if (player && vid) subs_draw(vid, vcu);
  if (vcu > 0.01f && player) {
    snprintf(vctl_title, sizeof vctl_title, "%s", it->name[0] ? it->name : it->file);
    snprintf(vctl_sub, sizeof vctl_sub, "%s", it->category ? it->category : ""); vctl_from[0] = 0;
    vctl_can_save = 0;
    vctl_subs = subs_there() ? 2 - cfg.nosubs : 0;
    vctl_can_lock = 1;
    vctl_loop = vc_loops(1);
    vctl_draw(vid, vcu);
    vctl_can_lock = 0;
  }
  if (vctl_subs_tapped) { vctl_subs_tapped = 0; subs_flip(); }
  if (vctl_loop_tapped) { vctl_loop_tapped = 0; if (vid) vc_loop_flip(vid, 1); }

  { // (a seek taking a moment, or it's being made ready)
    LvVideo *v = vid_clip ? NULL : vid;
    const int seen = v && (is_frame || lv_video_making(v));
    vc_waits_draw(v, seen && lv_video_buffering(v), seen, avail_h / 2, NULL);
  }
  if (vid && !vid_clip) vctl_flash_draw();
  next_up_draw(player ? vid : NULL, cu);
  if (slideshow) slide_draw(cu);
  // --- the filmstrip: the ones either side, to jump to, or to go through with a finger (filmstrip.c) ---
  film_place(lmove.go.x / span, is_video(it) && !vid && !no_open);
  if (chrome && details_y < 0.05f && nshown > 1 && !slideshow) film_draw(cu, off, show);

  // --- the details, pulled up from below (as in the phone's full view) ---
  if (vtouch.pull0 < 0) spring(&details_sp, details != 0, 0.29f, details ? 0.84f : 1, 0.002f);
  details_y = fmaxf(0, details_sp.x);
  if (details_y > 0.01f) {
    const float top = H - 300;
    GROUP(0, 300 * (1 - details_y), 1, 0, 0, 1);
    rrect(0, top, W, 330, 20, with_alpha(SURF, 250));
    rrect(W / 2 - 24, top + 8, 48, 5, 3, with_alpha(TEXT, 60));
    int ii = shown[vk];
    // (what's in it comes up a little after it, line by line)
#define LATER(k) GROUP(0, fmaxf(0, 1 - details_y) * (26 + (k) * 16), 1, 0, 0, cv_part(details_y, 0.1f * (k), 0.5f + 0.1f * (k)))
    const int ready = details && details_y > 0.6f; // (up: it answers a tap)
    { LATER(0); text_fit(30, top + 46, TEXT, 22, it->name[0] ? it->name : it->file, W - 420); }
    // editing, as the phone does: the stars, the level dial, the category, the tags, delete
    // (↑↓ choose, ←→ change, ✕ for tags and delete; or touch)
    enum { E_STARS, E_LEVEL, E_CAT, E_TAGS, E_DELETE, E_SIMILAR, E_N };
    static int efocus;
    const int by = top + 128; // (the last three under the dial and its name)
    float lit[E_N];
    for (int k = 0; k < E_N; k++) lit[k] = follow_from(key_of(22, 1, k), efocus == k, efocus == k, 0.34f); // (the light goes from one to the next)
#define LIT(k, on) mix_col(SURF2, on, lit[k])
    char cl[96];
    snprintf(cl, sizeof cl, "\u2039 %s \u203a", it->category);
    const float cw2 = follow_from(key_of(22, 2, 1), text_w(15, cl) + 24, text_w(15, cl) + 24, 0.4f);
    {
      LATER(1);
      if (lit[E_STARS] > 0) rrect(W - 400, top + 16, 110, 40, 10, with_alpha(SURF2, (int)(255 * lit[E_STARS])));
      stars(ii, W - 390, top + 46, efocus == E_STARS);
      if (lit[E_LEVEL] > 0) rrect(W - 190, top + 14, 170, 104, 10, with_alpha(SURF2, (int)(255 * lit[E_LEVEL])));
      level_dial(ii, W - 105, top + 92, 62, efocus == E_LEVEL);
      rrect(W - 400, top + 62, cw2, 28, 14, LIT(E_CAT, ACC));
      roll_text(key_of(22, 3, 1), W - 388, top + 82, mix_col(TEXT, RGBA(20, 12, 16, 255), lit[E_CAT]), 15, cl, 0);
    }
    {
      LATER(2);
      rrect(W - 400, by, 100, 28, 14, LIT(E_TAGS, ACC));
      text_center(W - 350, by + 20, mix_col(TEXT, RGBA(20, 12, 16, 255), lit[E_TAGS]), 14, "Edit tags");
      rrect(W - 292, by, 90, 28, 14, LIT(E_DELETE, RGBA(220, 70, 80, 255)));
      text_center(W - 247, by + 20, TEXT, 14, "Delete");
      rrect(W - 194, by, 104, 28, 14, LIT(E_SIMILAR, ACC));
      text_center(W - 142, by + 20, mix_col(TEXT, RGBA(20, 12, 16, 255), lit[E_SIMILAR]), 14, "\u2248 Similar");
    }
#undef LIT
    if (ready) {
      static const Rect at[E_N] = {{W - 400, H - 300 + 16, 110, 40}, {W - 190, H - 300 + 14, 170, 104}, {W - 400, H - 300 + 62, 0, 28}, {W - 400, H - 300 + 128, 100, 28}, {W - 292, H - 300 + 128, 90, 28}, {W - 194, H - 300 + 128, 104, 28}};
      focus_ring_box(at[efocus].x, at[efocus].y, efocus == E_CAT ? cw2 : at[efocus].w, at[efocus].h, efocus == E_STARS || efocus == E_LEVEL ? 10 : 14);
    }
    if (ready && hit(W - 400, (int)top + 62, cw2 / 2, 28)) { sfx(SFX_TOGGLE); set_category(ii, -1); }
    else if (ready && hit(W - 400 + cw2 / 2, (int)top + 62, cw2 / 2, 28)) { sfx(SFX_TOGGLE); set_category(ii, 1); }
    int act = 0;
    if (ready && hit(W - 194, by, 104, 28)) { efocus = E_SIMILAR; act = 1; }
    if (ready && hit(W - 400, by, 100, 28)) { efocus = E_TAGS; act = 1; }
    if (ready && hit(W - 292, by, 90, 28)) { efocus = E_DELETE; act = 1; }
    if (details) {
      if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
      if (in.pressed & SCE_CTRL_DOWN) efocus = (efocus + 1) % E_N;
      if (in.pressed & SCE_CTRL_UP) efocus = (efocus + E_N - 1) % E_N;
      int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
      if (d && efocus == E_STARS) { sfx(SFX_TOGGLE); int q = it->quality + d; set_int(ii, "quality", q < 1 ? 1 : q > 3 ? 3 : q); }
      if (d && efocus == E_LEVEL) { sfx(SFX_TICK); int l = it->nsfw + d; set_int(ii, "nsfw", l < 1 ? 1 : l > 10 ? 10 : l); }
      if (d && efocus == E_CAT) { sfx(SFX_TOGGLE); set_category(ii, d); }
      if ((in.pressed & SCE_CTRL_CROSS) || act) {
        if (efocus == E_TAGS && !ime_open) item_tags_ask(ii);
        else if (efocus == E_SIMILAR) {
          // (the Library searched for what this one's most about)
          char q[160];
          similar_tags(it->tags, NULL, q, sizeof q);
          if (!q[0]) { sfx_nope(); say("No tags here to go by"); }
          else {
            details = 0;
            close_viewer();
            // (either of them: "~a ~b")
            char *sp = strchr(q, ' ');
            if (sp) { *sp = 0; snprintf(query, sizeof query, "~%s ~%s", q, sp + 1); *sp = ' '; }
            else snprintf(query, sizeof query, "%s", q);
            search_changed();
            char m[200];
            snprintf(m, sizeof m, "Like this: %s", q);
            say(m);
            return;
          }
        }
        else if (efocus == E_DELETE) {
          save_edits_now();
          int k = vk;
          stop_video();
          details = 0;
          const Place at = lfly.was;
          if (delete_item(ii) == 0) {
            if (!nshown) { screen = S_LIBRARY; return; }
            show_item(k < nshown ? k : nshown - 1);
            page_gone(&lmove, &at, lv_por);
          }
          return;
        }
      }
    }
    char line[256];
    snprintf(line, sizeof line, "%s  ·  %s%s", it->category, is_video(it) ? "Video" : is_gif(it) ? "GIF" : "Picture", it->nsfw ? "  ·  NSFW" : "");
    { LATER(1); text_fit(30, top + 78, DIM, 16, line, W - 440); }
    if (it->width) {
      LATER(2);
      if (is_video(it)) snprintf(line, sizeof line, "%d × %d  ·  %d:%02d", it->width, it->height, (int)it->duration / 60, (int)it->duration % 60);
      else snprintf(line, sizeof line, "%d × %d", it->width, it->height);
      text(30, top + 104, FAINT, 15, line);
    }
    snprintf(line, sizeof line, "Seen %lld %s  ·  %lld %s  ·  added %.10s", lv_views_of(&vault, it), lv_views_of(&vault, it) == 1 ? "time" : "times",
             lv_likes_of(&vault, it), lv_likes_of(&vault, it) == 1 ? "heart" : "hearts", it->added);
    { LATER(3); text(30, top + 130, FAINT, 15, line); }
    {
    LATER(4);
    if (it->collection[0]) { snprintf(line, sizeof line, "In “%s”", it->collection); text_fit(30, top + 156, DIM, 15, line, W - 440); }
    // tags as chips
    float tx = 30, ty = top + 172;
    char tags[1024];
    snprintf(tags, sizeof tags, "%s", it->tags);
    for (char *s = strtok(tags, " "); s; s = strtok(NULL, " ")) {
      int w = text_w(14, s) + 22;
      if (tx + w > W - 30) { tx = 30; ty += 32; }
      if (ty > H - 30) break;
      rrect(tx, ty, w, 26, 13, SURF2);
      text(tx + 11, ty + 18, TEXT, 14, s);
      if (ready && hit((int)tx, (int)ty, w, 26)) {
        snprintf(query, sizeof query, "%s", s);
        close_viewer();
        cat = -1;
        search_changed();
        return;
      }
      tx += w + 6;
    }
    if (it->source[0] && ty < H - 40) text_fit(30, ty + 52, FAINT, 13, it->source, W - 60);
    }
#undef LATER
  }
}
