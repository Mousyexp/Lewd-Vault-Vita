// The full view drawn, and its buttons and touches.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static void draw_viewer(void) {
  if (nshown == 0) { screen = S_LIBRARY; return; }
  if (lib_reading_comic()) { draw_lib_comic(); return; } // (a comic's page: the comic reader)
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
      if (!vid_clip && !slideshow) { int t = resume_of(it); if (t > 0) resume_to = (int64_t)t * 1000; }
    }
    pthread_mutex_unlock(&cmx);
  }
  int backdrop = hero_backdrop(&vhero);
  if (backdrop < 255) vita2d_draw_rectangle(0, 0, W, H, BG);
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, backdrop));
  xfade_wanted = slideshow && so.fade;
  // the thumbnails wanted here: this one (its glow) and the filmstrip's
  {
    int want_t[16], nwt = 0;
    // (this one and the next and last always, to show at once on a swipe; the rest of the filmstrip's
    //  only while it can show: not in a slideshow, a video, or with the controls hidden)
    int strip = !slideshow && !(vid && !vid_clip) && frame_no < chrome_until;
    for (int d = 0; d < (strip ? 11 : 3) && nwt < 16; d++) {
      int k = vk + (d % 2 ? (d + 1) / 2 : -(d / 2));
      if (k >= 0 && k < nshown && !thumb_of(shown[k]) && tstate[shown[k]] != 3) want_t[nwt++] = shown[k];
    }
    if (nwt) ask_thumbs(want_t, nwt);
  }
  // --- the glow: the picture's own colours, dim, filling the screen around it ---
  vita2d_texture *th_now = thumb_of(shown[vk]);
  // (behind the picture: black; or its colours glowing; or its main colour, flat or fading to black)
  if (!eco_on && cfg.glow == 1 && th_now && zoom < 1.01f && backdrop == 255) draw_cover(th_now, 0, 0, W, H, RGBA(255, 255, 255, 60));
  else if (!eco_on && cfg.glow >= 2 && th_now && zoom < 1.01f && backdrop == 255) {
    static int at_item = -1; static unsigned main_col;
    if (at_item != shown[vk]) { // (its main colour: the thumbnail's pixels averaged, a few of them)
      at_item = shown[vk];
      const uint8_t *d = vita2d_texture_get_datap(th_now);
      unsigned st = vita2d_texture_get_stride(th_now), tw = vita2d_texture_get_width(th_now), thh = vita2d_texture_get_height(th_now);
      unsigned long r = 0, g = 0, b = 0, n = 0;
      for (unsigned y = 0; d && y < thh; y += 6) for (unsigned x = 0; x < tw; x += 6) { const uint8_t *p = d + y * st + x * 4; r += p[0]; g += p[1]; b += p[2]; n++; }
      main_col = n ? RGBA(r / n, g / n, b / n, 255) : RGBA(0, 0, 0, 255);
    }
    unsigned dim = mix_col(main_col, RGBA(0, 0, 0, 255), 0.45f);
    if (cfg.glow == 2) vita2d_draw_rectangle(0, 0, W, H, dim);
    else { vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255)); grad(0, 0, W, H, dim, 255, 0, 0); }
  }
  // --- what's shown: the video's frame, else the picture (the thumbnail while it loads; in a
  //     fading slideshow, the one before until this one is ready) ---
  vita2d_texture *t = NULL;
  int is_frame = 0;
  if (vid && !vid_clip && lv_video_failed(vid) && it->path) {
    // (the hardware turned its picture down: the same file again through the system player, once)
    static int rescued = -1;
    if (rescued != shown[vk]) {
      rescued = shown[vk];
      if (lv_video_pos(vid) > 10000) resume_to = (int64_t)lv_video_pos(vid); // (on from here)
      video_close_later(vid);
      vid = NULL;
      vopen_sys_next = 1; // (opened on the closer's thread, as any video: never on this one)
      video_open_async(it->path, NULL, 1);
    }
  }
  if (vid) { t = lv_video_frame(vid); is_frame = t != NULL; }
  vc_frame = is_frame ? t : NULL; if (is_frame) { vc_fw = lv_video_width(vid); vc_fh = lv_video_height(vid); vs_feed(vid, t, vc_fw, vc_fh); }
  int no_open = is_video(it) && !vid && !vopen_ready && vopen_fail_gen == vopen_gen; // (no player takes it: said, not a spinner for good)
  if (!t) t = big_item == shown[vk] ? big_tex : NULL;
  if (!t && xfade_wanted && big_tex && big_item >= 0 && !vid) t = big_tex;
  if (!t) t = th_now;
  float avail_h = H - details_y * 300;
  // the slide's motion (pictures in a slideshow): a slow pan, a slow zoom, or breathing
  float ms = 1, mdx = 0, mdy = 0;
  if (slideshow && so.motion && !is_frame && t != th_now) {
    float p = (frame_no - slide_at) / (pace_now() * 60.0f);
    p = p < 0 ? 0 : p > 1 ? 1 : p;
    float e = p * p * (3 - 2 * p);
    if (so.motion == 1) { ms = 1.08f; mdx = mo_x * W * 0.03f * (1 - 2 * e); mdy = mo_y * H * 0.02f * (1 - 2 * e); }
    else if (so.motion == 2) { ms = 1 + 0.12f * (1 - (1 - p) * (1 - p)); mdx = mo_x * W * 0.02f * p; mdy = mo_y * H * 0.02f * p; }
    else { ms = 1 + 0.015f * (1 - cosf((frame_no - slide_at) * 6.2832f / 252)); }
  }
  // (the picture before, fading out under this one)
  float fade = 1;
  if (fade_tex) {
    unsigned age = frame_no - fade_at;
    if (age >= 36 || !slideshow) { release_tex(fade_tex); fade_tex = NULL; }
    else {
      fade = age / 36.0f;
      float fw = vita2d_texture_get_width(fade_tex), fh = vita2d_texture_get_height(fade_tex);
      float fs = fminf(W / fw, avail_h / fh) * (so.motion == 1 ? 1.08f : 1), fx = (W - fw * fs) / 2, fy = (avail_h - fh * fs) / 2;
      if (own_size(fw, fh, fw * fs, fh * fs)) { fs = 1; fx = roundf(fx); fy = roundf(fy); }
      vita2d_draw_texture_tint_scale(fade_tex, fx, fy, fs, fs, RGBA(255, 255, 255, (int)(255 * (1 - fade))));
    }
  }
  if (t && is_frame && (lv_video_width(vid) < 1 || lv_video_height(vid) < 1)) t = th_now, is_frame = 0; // (no size yet)
  if (t && (vita2d_texture_get_width(t) < 1 || vita2d_texture_get_height(t) < 1)) t = NULL;
  // (how it's shown: Viewing's size and orientation, for a video or a picture)
  view_tall = it->height > it->width * 1.15f;
  if (vid && lv_video_width(vid) > 0) view_tall = lv_video_height(vid) > lv_video_width(vid) * 1.15f; // (a video: its own frames' shape)
  else if ((it->width < 1 || it->height < 1) && th_now) view_tall = vita2d_texture_get_height(th_now) > vita2d_texture_get_width(th_now) * 1.15f; // (size not known yet: its thumbnail's)
  int isv = is_video(it), por = view_portrait(isv);
  lv_por = por; lv_mx = lv_my = 0;
  lv_aw = por ? avail_h : W; lv_ah = por ? W : avail_h;
  if (t) {
    float tw = is_frame ? lv_video_width(vid) : vita2d_texture_get_width(t);
    float th = is_frame ? lv_video_height(vid) : vita2d_texture_get_height(t);
    // (a tall page, fitted: the screen's width, scrolled down; the thumbnail, cropped, stays whole meanwhile)
    tall_fit = !por && view_mode(isv) == VF_FIT && !is_frame && t != th_now && th > tw * 2.2f;
    float sx, sy;
    if (tall_fit) sx = sy = W / tw;
    else view_fit(view_mode(isv), tw, th, is_frame ? tw : it->width, is_frame ? th : it->height, lv_aw, lv_ah, &sx, &sy);
    sx *= zoom * ms; sy *= zoom * ms;
    float dw = tw * sx, dh = th * sy;
    if (!is_frame && !slideshow && !tall_fit && !vhero.closing && vhero.drag <= 0) {
      t = big_exact(t, dw, dh);
      tw = vita2d_texture_get_width(t); th = vita2d_texture_get_height(t); sx = dw / tw; sy = dh / th;
    }
    if (ms == 1 && own_size(tw, th, dw, dh)) { sx = sy = 1; dw = tw; dh = th; } // (each of its pixels one of the screen's)
    // keep a zoomed (or bigger than the screen) picture's edges on screen
    float mx = fmaxf(0, (dw - lv_aw) / 2), my = fmaxf(0, (dh - lv_ah) / 2);
    lv_mx = mx; lv_my = my;
    if (tall_fit && tall_top) { pan_y = my; tall_top = 0; }
    if (tall_fit) { pan_y += tall_v * ft; tall_v *= decay(0.93f); if (fabsf(tall_v) < 0.3f) tall_v = 0; tall_my = my; }
    pan_x = fminf(mx, fmaxf(-mx, pan_x));
    pan_y = fminf(my, fmaxf(-my, pan_y));
    float x = (W - dw) / 2 + pan_x + swipe_x + mdx, y = (avail_h - dh) / 2 + pan_y + mdy;
    if (sx == 1 && sy == 1) { x = roundf(x); y = roundf(y); }
    // (the way round changed: it turns a quarter, smoothly, growing or shrinking to its new fit)
    static float por_anim; static int por_item = -1;
    if (por_item != shown[vk]) { por_item = shown[vk]; por_anim = por; }
    por_anim += ((por ? 1.0f : 0.0f) - por_anim) * ease(0.2f);
    if (fabsf(por_anim - (por ? 1 : 0)) < 0.01f) por_anim = por;
    if (por_anim > 0.0f && por_anim < 1.0f) {
      float sL = fminf(W / tw, avail_h / th), sP = fminf(avail_h / tw, W / th), sc = sL + (sP - sL) * por_anim;
      vita2d_draw_texture_part_tint_scale_rotate(t, W / 2.0f, avail_h / 2.0f, 0, 0, tw, th, sc, sc, por_anim * 1.5707963f, RGBA(255, 255, 255, 255));
    }
    else if (por) {
      view_draw(t, 1, tw, th, pan_x + swipe_x + mdx, pan_y + mdy, sx, sy, avail_h, RGBA(255, 255, 255, fade < 1 ? (int)(255 * fade) : 255));
      if (is_frame && fade >= 1) view_mix(vid, 1, tw, th, pan_x + swipe_x + mdx, pan_y + mdy, sx, sy, avail_h);
    }
    else if (vopen_has && frame_no - vopen_at < 14 && !slideshow) {
      // (just opened from its card: it grows out of the card to its place, uncropping as it goes)
      float e = (frame_no - vopen_at) / 14.0f; e = 1 - (1 - e) * (1 - e) * (1 - e);
      float rx = vopen_card.x + (x - vopen_card.x) * e, ry = vopen_card.y + (y - vopen_card.y) * e;
      float rw = vopen_card.w + (dw - vopen_card.w) * e, rh = vopen_card.h + (dh - vopen_card.h) * e;
      draw_in_rect(t, tw, th, rx, ry, rw, rh, 1 - e, RGBA(255, 255, 255, 255));
    }
    else if (vhero.drag > 0 || vhero.closing) {
      // (swiped down: smaller, following the finger; let go, into its card)
      Rect card;
      int has = lib_card_target(vk, &card);
      float hx = x, hy = y, hw = dw, hh = dh;
      float e = hero_place(&vhero, &hx, &hy, &hw, &hh, card, has);
      draw_in_rect(t, tw, th, hx, hy, hw, hh, e, RGBA(255, 255, 255, 255));
    } else {
      hero_place(&vhero, &x, &y, &dw, &dh, (Rect){0}, 0);
      vita2d_draw_texture_tint_part_scale(t, x, y, 0, 0, tw, th, sx, sy, RGBA(255, 255, 255, fade < 1 ? (int)(255 * fade) : 255));
      if (is_frame && fade >= 1) view_mix(vid, 0, tw, th, x, y, sx, sy, avail_h);
    }
  } else {
    if (big_failed || no_open) text_center(W / 2, H / 2, DIM, 18, "This file can't be shown on the Vita");
    else spinner(W / 2, H / 2, 24);
  }
  if (vid && !vid_clip && !is_frame) no_picture_note(vid);
  if (vid && !vid_clip && vc_dim > 0.01f) vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(255 * vc_dim))); // (dimmed by a drag on the left)
  if (vhero.closing || (!t && vhero.drag > 0)) {
    // (flying home: nothing else drawn or done; closed once it's there)
    if (hero_done(&vhero) || !t) { memset(&vhero, 0, sizeof vhero); close_viewer(); }
    return;
  }
  if (!it->path) text_center(W / 2, (int)avail_h - 30, ACC2, 16, "This file isn't on the memory card (only its thumbnail)");
  else if (t && no_open) text_center(W / 2, (int)avail_h - 30, ACC2, 16, "The Vita can't play this video");
  // (the full picture, or the video, still on its way: a small spinner in the corner)
  if (t && ((!vid && !is_video(it) && !is_gif(it) && big_item != shown[vk] && !big_failed) || ((is_video(it) || is_gif(it)) && !vid && !vopen_ready && vopen_fail_gen != vopen_gen))) spinner(W - 34, H - 34, 12);
  // (a video saved without its length (the site didn't say): written once the player knows it, so its
  //  card shows it, not 0:00)
  if (vid && !vid_clip && vid_item >= 0 && vid_item < vault.n && vault.items[vid_item].duration <= 0 && lv_video_duration(vid) > 0) {
    char ds[32]; lv_num_or_empty(round(lv_video_duration(vid) / 100.0) / 10.0, ds, sizeof ds);
    if (lv_item_set(&vault, vid_item, "duration", ds) == 0) edited();
  }
  if (vid && !vid_clip && resume_to >= 0 && lv_video_duration(vid) > 0) {
    lv_video_seek(vid, resume_to);
    char a1[16], m[64];
    fmt_time((uint64_t)resume_to, a1, sizeof a1);
    snprintf(resumed_msg, sizeof resumed_msg, "Carrying on from %s", a1);
    (void)m;
    resume_to = -1;
    resumed_at = frame_no ? frame_no : 1;
  }
  // (just carried on: one glass box saying from where, its right part starting from the beginning)
  if (vid && resumed_at && frame_no - resumed_at < 300) {
    const char *l2 = "\u21ba From the start";
    int w1 = text_w(15, resumed_msg) + 28, w2 = text_w(15, l2) + 28, bw = w1 + w2, bx = W / 2 - bw / 2, by = 76; // (at the top: clear of the strip and the bar)
    float u = fminf(1, (frame_no - resumed_at) / 12.0f), fade = frame_no - resumed_at > 270 ? (300 - (frame_no - resumed_at)) / 30.0f : 1;
    by -= (int)((1 - u) * 20);
    glass(bx, by, bw, 42, 0);
    text(bx + 14, by + 27, with_alpha(TEXT, (int)(255 * fade)), 15, resumed_msg);
    vita2d_draw_rectangle(bx + w1, by + 8, 1, 26, with_alpha(TEXT, 60));
    rrect(bx + w1 + 4, by + 4, w2 - 8, 34, 17, with_alpha(ACC, (int)(150 * fade)));
    text(bx + w1 + 14, by + 27, with_alpha(TEXT, (int)(255 * fade)), 15, l2);
    if (hit(bx + w1, by, w2, 42)) { lv_video_seek(vid, 0); resumed_at = 0; sfx(SFX_SELECT); in.tap = 0; }
  } else resumed_at = 0;
  if (vid && !vid_clip && ab_a >= 0 && ab_b > ab_a && (int64_t)lv_video_pos(vid) >= ab_b) lv_video_seek(vid, ab_a);
  if (vid && vid_clip && is_video(it)) text_center(W / 2, 30, with_alpha(TEXT, 200), 15, "Preview clip: the Vita can't play this video's own file");

  // (the one shown is here: the next picture decoded ahead, kept for when it's swiped to)
  // (and then the one before it: swiping back is at once too. The two kept are those either side; the
  //  way it was last swiped asked first. Looked at every other frame, not every tenth: the next one
  //  starts decoding as soon as this one's in)
  bigc_near[0] = vk > 0 && vk <= nshown ? shown[vk - 1] : -1; bigc_near[1] = vk + 1 < nshown ? shown[vk + 1] : -1;
  if (slideshow) { // (the next slide, whichever it is, decoded ahead once this one's in: it shows at once when due)
    int nk = slide_next_k();
    bigc_near[0] = -1; bigc_near[1] = nk >= 0 ? shown[nk] : -1;
    if (nk >= 0 && big_item == shown[vk] && big_pref_item < 0 && !vid && (frame_no & 1) == 0) {
      int nx = shown[nk];
      const LvItem *ni = &vault.items[nx];
      if (bigc_item[0] != nx && bigc_item[1] != nx && nx != big_pref_bad && !is_video(ni) && !is_gif(ni) && !is_tall(ni) && ni->path && !is_locked(nx) && ahead_ok()) {
        big_pref_item = nx; big_prefetching = 1; ask_big(nx); big_prefetching = 0;
      }
    }
  }
  if (big_item == shown[vk] && big_pref_item < 0 && !fine_busy(&vfine) && !vid && zoom < 1.01f && !slideshow && (frame_no & 1) == 0) {
    static int last_vk = -1, back_dir;
    if (last_vk >= 0 && vk != last_vk) back_dir = vk < last_vk;
    last_vk = vk;
    for (int pass = 0; pass < 2; pass++) {
      int j = (pass == 0) != back_dir ? vk + 1 : vk - 1;
      if (j < 0 || j >= nshown) continue;
      int nx = shown[j];
      const LvItem *ni = &vault.items[nx];
      if (bigc_item[0] == nx || bigc_item[1] == nx || nx == big_pref_bad) continue;
      if (!is_video(ni) && !is_gif(ni) && !is_tall(ni) && ni->path && !is_locked(nx) && ahead_ok()) {
        big_pref_item = nx; big_prefetching = 1; ask_big(nx); big_prefetching = 0;
      }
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
      float hf = hold_from ? fminf(1, (frame_no - hold_from) / 60.0f) : 0;
      circle(VC_LOCK_X, VC_LOCK_Y, 22, RGBA(0, 0, 0, 170));
      arc(VC_LOCK_X, VC_LOCK_Y, 24, 2, 0, hf, ACC);
      padlock(VC_LOCK_X, VC_LOCK_Y - 1, 0, TEXT);
      text(VC_LOCK_X + 32, VC_LOCK_Y + 5, DIM, 13, "Hold to unlock");
    }
    in.touching = 0; in.tap = 0; in.dbl = 0; in.flicked = 0; in.moved = 0;
  }
  // (a video: up and down on its left third darkens or brightens it; on its right third, the volume)
  static int side_drag; static unsigned side_at;
  if (vid && !vid_clip && in.touching && zoom < 1.01f && !lv_por && details_y < 0.05f) {
    float mdy = in.ty - in.down_y, mdx = in.tx - in.down_x;
    if (!side_drag && (in.down_x < W / 3 || in.down_x > W * 2 / 3) && in.down_y > 130 && in.down_y < VC_BAR_Y - 60 && fabsf(mdy) > 14 && fabsf(mdy) > fabsf(mdx) * 1.5f) side_drag = in.down_x < W / 3 ? 1 : 2;
    if (side_drag == 1) vc_dim = fminf(0.7f, fmaxf(0, vc_dim + in.drag_dy / 360.0f));
    if (side_drag == 2) { cfg.volume = (int)fminf(100, fmaxf(0, cfg.volume - in.drag_dy / 3.0f)); lv_video_set_volume(vid, cfg.volume * 32768 / 100); }
    if (side_drag) side_at = frame_no;
  } else if (!in.touching) { if (side_drag == 2) cfg_save(); side_drag = 0; }
  if (side_at && frame_no - side_at < 50 && vid) { // (its level, a tall pill at that side)
    static int last_side; if (side_drag) last_side = side_drag;
    int sd = last_side;
    float lv = sd == 1 ? 1 - vc_dim / 0.7f : cfg.volume / 100.0f, al = fminf(1, (50 - (frame_no - side_at)) / 15.0f);
    float px = sd == 1 ? 60 : W - 60, py = H / 2 - 90, pw = 36, ph = 180;
    rrect_round(px - pw / 2, py, pw, ph, 18, RGBA(0, 0, 0, (int)(170 * al)));
    rrect_round(px - pw / 2 + 4, py + 4 + (ph - 8) * (1 - lv), pw - 8, (ph - 8) * lv, 14, with_alpha(sd == 1 ? TEXT : ACC, (int)(230 * al)));
    if (sd == 1) { circle(px, py + ph + 22, 6, with_alpha(TEXT, (int)(255 * al))); for (int r2 = 0; r2 < 8; r2++) { float an = r2 * 0.785f; circle(px + cosf(an) * 11, py + ph + 22 + sinf(an) * 11, 1.6f, with_alpha(TEXT, (int)(255 * al))); } }
    else text_center((int)px, (int)(py + ph + 30), with_alpha(ACC, (int)(255 * al)), 20, "\u266a");
  }
  if (side_drag) { swipe_x = 0; chrome_until = frame_no + 360; }
  else if (vid && !vid_clip && vctl_owns_touch(frame_no < chrome_until || lv_video_paused(vid))) { swipe_x = 0; chrome_until = frame_no + 360; } // (and the controls stay while it's held)
  else if (in.touching && details_y < 0.5f) {
    if (in.tcount >= 2) {
      static float pmx, pmy;
      view_pinch(lv_por, lv_aw, lv_ah, &zoom, &pan_x, &pan_y, &pinch_d0, &zoom0, &pmx, &pmy);
    } else if (in.multi && zoom <= 1.01f) { pinch_d0 = 0; swipe_x = 0; // (the pinch's last finger: nothing till it lifts)
    } else {
      pinch_d0 = 0;
      if (zoom > 1.01f) { pan_x += view_dx(lv_por, in.drag_dx, in.drag_dy); pan_y += view_dy(lv_por, in.drag_dx, in.drag_dy); }
      else if (tall_fit && fabsf((float)(in.ty - in.down_y)) >= fabsf((float)(in.tx - in.down_x))) { pan_y += in.drag_dy; tall_v = 0; }
      else if (!tall_fit && view_drag(lv_por, zoom, lv_mx, lv_my, &pan_x, &pan_y, &swipe_x)) {}
      else if (hero_drag(&vhero, !slideshow && !tall_fit && fabsf(swipe_x) < 4 && details_y < 0.05f)) {}
      else if (fabsf((float)(in.tx - in.down_x)) > fabsf((float)(in.ty - in.down_y))) swipe_x += in.drag_dx;
      else if (in.ty - in.down_y < -60) { details = 1; }
    }
  } else {
    pinch_d0 = 0;
    if (hero_release(&vhero)) { sfx(SFX_BACK); return; }
    if (in.flicked && tall_fit && zoom < 1.01f && fabsf(in.fvy) > fabsf(in.fvx)) tall_v = in.fvy * 1.4f;
    if (swipe_x > 120) { swipe_x = 0; sfx(SFX_TICK); show_item(vk - 1); return; }
    if (swipe_x < -120) { swipe_x = 0; sfx(SFX_TICK); show_item(vk + 1); return; }
    swipe_x *= decay(0.7f);
    if (zoom < 1.01f) zoom = 1;
  }
  int64_t vseek = INT64_MIN;
  if (in.dbl && vid && !vid_clip && details_y < 0.5f && vctl_dbl_side(in.tap_x)) {
    // (a double tap at a side of a video: ten seconds back or on)
    int s = vctl_dbl_side(in.tap_x);
    vseek = (int64_t)lv_video_pos(vid) + s * 10000;
    vflash(s);
  }
  else if (in.dbl && cfg.dbltap && details_y < 0.5f) { sfx(SFX_DONE); char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = frame_no ? frame_no : 1; heart_at = frame_no ? frame_no : 1; }
  else if (in.dbl) { zoom = zoom > 1.5f ? 1 : 2.5f; float ox, oy; view_tap_off(lv_por, lv_aw, lv_ah, &ox, &oy); pan_x = ox * (zoom - 1); pan_y = oy * (zoom - 1); }
  else if (in.tap && details_y < 0.5f) {
    int chrome_on = frame_no < chrome_until || (vid && !vid_clip && lv_video_paused(vid));
    if (vid && !vid_clip && chrome_on && vctl_tap(vid, in.tap_x, in.tap_y, &vseek)) chrome_until = frame_no + 360;
    else if (frame_no < chrome_until && res_info_tap()) chrome_until = frame_no + 1200; // (the controls stay while it's read)
    else if (frame_no < chrome_until && fv_back_hit()) { view_leave(); return; }
    else if (frame_no < chrome_until && in.tap_x > W - 70 && in.tap_y < 60) { details = 1; }
    else if (frame_no < chrome_until && view_btn_hit(is_video(it), VH_VIEW_RX)) { view_options_open(is_video(it)); return; }
    else if (frame_no < chrome_until && hypotf(in.tap_x - VH_HEART_X, in.tap_y - VH_HEART_Y) < 32) { char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = frame_no ? frame_no : 1; sfx(SFX_DONE); }
    else if (frame_no < chrome_until && !slideshow && nshown > 1 && in.tap_y > H - 90 - (vid && !vid_clip ? 118 : 0) && in.tap_y < H - (vid && !vid_clip ? 118 : 0)) {} // (the filmstrip's)
    else chrome_until = frame_no < chrome_until ? frame_no : frame_no + 240;
  }

  // (a swipe across the rear touchpad: the next or the one before)
  {
    static float back_sw;
    if (in.back_on) back_sw += in.bdx; else back_sw = 0;
    if (back_sw < -160 || back_sw > 160) { int dir = back_sw < 0 ? 1 : -1; back_sw = 0; sfx(SFX_TICK); show_item(dir > 0 && ss.on && slideshow ? session_pick(vk) : vk + dir); return; }
  }
  // --- buttons ---
  int playing_real = vid && !vid_clip;
  (void)playing_real; // (←→ go to the next or previous one, a video too: skipping is on the screen's buttons)
  unsigned next_b = details ? SCE_CTRL_RTRIGGER : (SCE_CTRL_RIGHT | SCE_CTRL_RTRIGGER);
  unsigned prev_b = details ? SCE_CTRL_LTRIGGER : (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER);
  if ((in.pressed & next_b) && !(in.now & SCE_CTRL_LTRIGGER)) { sfx(SFX_TICK); show_item(ss.on && slideshow ? session_pick(vk) : vk + 1); return; }
  if ((in.pressed & prev_b) && !(in.now & SCE_CTRL_RTRIGGER)) { sfx(SFX_TICK); show_item(vk - 1); return; }
  if (in.pressed & SCE_CTRL_CIRCLE) { if (details) details = 0; else { view_leave(); return; } }
  if (in.pressed & SCE_CTRL_TRIANGLE) { sfx(details ? SFX_CLOSE : SFX_OPEN); details = !details; }
  if (in.pressed & SCE_CTRL_SQUARE) { sfx(SFX_DONE); char now[40]; now_iso(now, sizeof now); lv_liked(&vault, it, now); beat_at = heart_at = frame_no ? frame_no : 1; chrome_until = frame_no + 240; } // (the big heart, as a double tap shows)
  if (in.pressed & SCE_CTRL_START) {
    // (a slideshow goes through its own list: from here, if this one's in it, else from its start)
    if (!slideshow && !show_pool) { int was = shown[vk], k = show_pool_on(was); if (!nshown) { show_pool = 0; refilter(); say("No pictures, GIFs or short clips to show"); return; } if (shown[k] != was) { show_item(k); } else vk = k; }
    sfx(SFX_SLIDESHOW); slideshow = !slideshow; slide_at = frame_no; say(slideshow ? "Slideshow" : "Slideshow stopped");
  }
  if ((in.pressed & SCE_CTRL_CROSS) && !details) {
    if (vid && !vid_clip) lv_video_pause(vid, !lv_video_paused(vid));
    else { zoom = zoom > 1.5f ? 1 : 2.5f; pan_x = pan_y = 0; }
  }
  if (vid && !vid_clip && !details) {
    // ←→ ten seconds; ↑ faster (2×, 4×, back); ↓ the A-B loop (A here, B here, off)
    if (in.pressed & SCE_CTRL_UP) {
      int sp = lv_video_speed(vid) == 100 ? 200 : lv_video_speed(vid) == 200 ? 400 : 100;
      lv_video_set_speed(vid, sp);
      sfx(SFX_TOGGLE);
      say(sp == 100 ? "Normal speed" : sp == 200 ? "2\u00d7 (no sound)" : "4\u00d7 (no sound)");
    }
    if (in.pressed & SCE_CTRL_DOWN) {
      int64_t pos = (int64_t)lv_video_pos(vid);
      sfx(SFX_TOGGLE);
      if (ab_a < 0) { ab_a = pos; say("Loop: A set \u00b7 \u2193 again for B"); }
      else if (ab_b < 0 && pos > ab_a + 500) { ab_b = pos; lv_video_seek(vid, ab_a); say("Looping A to B \u00b7 \u2193 to stop"); }
      else { ab_a = ab_b = -1; say("Loop off"); }
      chrome_until = frame_no + 360;
    }
    if (vctl_stick(vid, -1)) chrome_until = frame_no + 240; // (the left stick: along it)
  } else if (!vid && !details && !tall_fit && zoom < 1.01f && (in.pressed & SCE_CTRL_UP)) {
    view_options_open(0); return; // (↑ on a picture: Viewing)
  } else if (zoom > 1.01f || (!tall_fit && (lv_mx > 1 || lv_my > 1))) {
    pan_x -= view_dx(lv_por, in.lx, in.ly) * 12; pan_y -= view_dy(lv_por, in.lx, in.ly) * 12;
  } else if (tall_fit && !details) {
    // a tall page: the stick scrolls, ↑↓ a screenful (↓ at its foot: the next page)
    pan_y -= in.ly * 16;
    if (in.pressed & SCE_CTRL_UP) tall_v = 22;
    if (in.pressed & SCE_CTRL_DOWN) { if (pan_y <= -tall_my + 2) { sfx(SFX_TICK); show_item(vk + 1); return; } tall_v = -22; }
  }
  if (in.now & SCE_CTRL_RTRIGGER && in.ly) zoom = fminf(6, fmaxf(1, zoom - in.ly * 0.05f));

  // --- the slideshow moves on by itself: pictures after the interval, videos when they end ---
  if (slideshow) {
    int is_moving = vid && !vid_clip;
    // (in a session, videos and GIFs stay half as long again as a picture, as the PC's 1.5x)
    float secs = ss.on ? pace_now() * (is_moving || vid ? 1.5f : 1) : (float)cfg.interval;
    int over = ss.on ? (is_moving && lv_video_ended(vid)) || frame_no - slide_at > (unsigned)(secs * 60)
                     : (is_moving && lv_video_ended(vid)) || (!is_moving && frame_no - slide_at > (unsigned)(secs * 60));
    if (over) {
      if (ss.on) {
        int n = session_pick(vk);
        if (n < 0) { slideshow = 0; say("Nothing more at this level"); }
        else show_item(n);
      } else if (cfg.shuffle && nshown > 1) { int n = slide_next_k(); ss_pre_k = -1; show_item(n >= 0 ? n : (vk + 1) % nshown); }
      else show_item(vk + 1);
      return;
    }
    float p = is_moving && !ss.on ? 0 : (frame_no - slide_at) / (secs * 60);
    vita2d_draw_rectangle(0, H - 3, W * fminf(1, p), 3, with_alpha(ACC, 200));
    // the session: how far it's come, a heart at the tip
    if (ss.on && ss.nst) {
      float q = (float)(ss.ms / (ss.nst * level_ms()));
      q = q > 1 ? 1 : q;
      vita2d_draw_rectangle(0, H - 9, W, 2, with_alpha(TEXT, 30));
      vita2d_draw_rectangle(0, H - 9, W * q, 2, with_alpha(ACC, 150));
      heart(fmaxf(8, W * q), H - 9, 5, ACC);
    }
  }
  // (a double tap's heart)
  if (heart_at && frame_no - heart_at < 40) {
    float a = 1 - (frame_no - heart_at) / 40.0f, sz = 20 + (frame_no - heart_at) * 0.6f;
    heart(W / 2, H / 2, sz, with_alpha(ACC, (int)(230 * a)));
    float e = ob_out((frame_no - heart_at) / 30.0f); // (small hearts bursting out of it, two colours)
    for (int k = 0; k < 10; k++) {
      float an = k * 0.628f + 0.2f, d = 30 + e * (90 + (k & 1) * 30);
      heart(W / 2 + cosf(an) * d, H / 2 + sinf(an) * d - e * 16, 6 + (k % 3) * 2, with_alpha(mix_col(ACC, k & 1 ? ACC2 : TEXT, 0.3f), (int)(230 * a)));
    }
  } else heart_at = 0;

  if (vseek != INT64_MIN && vid && !vid_clip) { lv_video_seek(vid, vseek < 0 ? 0 : vseek); chrome_until = frame_no + 300; }
  // --- the controls on top, fading away ---
  int chrome = (frame_no < chrome_until || details || (vid && !vid_clip && lv_video_paused(vid))) && vhero.drag <= 0;
  if (chrome) {
    int a = frame_no + 30 > chrome_until && !details ? (int)((chrome_until - frame_no) * 8) : 240;
    if (a > 240 || a < 0) a = 240;
    grad(0, 0, W, 64, RGBA(0, 0, 0, 255), 64 * a / 400, 0, 0);
    // back
    fv_back_draw(a);
    res_rel = !cfg.wfull; res_badge(it->width, it->height, a); res_rel = 0; // (its rank: by its resolution when saves are originals; else against the vault's biggest)
    char pos[48];
    snprintf(pos, sizeof pos, "%d of %d", vk + 1, nshown);
    text_center(W / 2, 36, with_alpha(TEXT, a), 17, pos);
    // heart and details
    view_btn_draw(is_video(it), a, VH_VIEW_RX);
    { // (the heart: how many times, and a pop with a +1 rising when it's given another)
      static int last_n = -1, last_it = -1; static unsigned pop_at;
      int nl = lv_likes_of(&vault, it);
      if (last_it == vk && nl > last_n && last_n >= 0) { pop_at = frame_no ? frame_no : 1; beat_at = pop_at; }
      last_it = vk; last_n = nl;
      float pu = pop_at ? (frame_no - pop_at) / 30.0f : 1, sc = 1;
      if (pu < 1) sc = 1 + 0.6f * sinf(pu * 3.14159f) * (1 - pu); else pop_at = 0;
      // (a big round glass button of its own: rose when it has hearts, its count in a little pill)
      float hx = VH_HEART_X, hy = VH_HEART_Y, hr = 25 * (1 + (sc - 1) * 0.4f);
      circle(hx, hy + 3, hr + 1, RGBA(0, 0, 0, a / 3));
      circle(hx, hy, hr, nl ? with_alpha(mix_col(ACC, RGBA(255, 90, 140, 255), 0.5f), a) : with_alpha(mix_col(SURF2, ACC, 0.2f), a * 200 / 255));
      gloss(hx, hy, hr, RGBA(255, 255, 255, a / 3));
      heart(hx, hy + 1, 11 * sc, nl ? RGBA(255, 255, 255, a) : with_alpha(TEXT, a));
      if (pu < 1) { // (small hearts bursting from the button)
        float e = ob_out(pu * 1.4f);
        for (int k = 0; k < 8; k++) { float an = k * 0.785f + 0.4f, d = hr + 4 + e * 30; heart(hx + cosf(an) * d, hy + sinf(an) * d, 4, with_alpha(mix_col(ACC, TEXT, (k & 1) * 0.4f), (int)(a * (1 - pu)))); }
      }
      if (nl > 0) { // (its count: a small pill under it; a new number rolls up into it, the old one up and out)
        char nb[12]; snprintf(nb, sizeof nb, "%d", nl); int pw = text_w(11, nb) + 12;
        rrect(hx - pw / 2.0f, hy + 15, pw, 18, 9, RGBA(0, 0, 0, a * 2 / 3));
        float r = pu < 1 ? ob_out(pu * 2) : 1;
        if (r < 1 && nl > 1) { char ob[12]; snprintf(ob, sizeof ob, "%d", nl - 1); text_center((int)hx, (int)(hy + 28 - r * 8), with_alpha(TEXT, (int)(a * (1 - r))), 11, ob); }
        text_center((int)hx, (int)(hy + 28 + (1 - r) * 8), with_alpha(TEXT, (int)(a * r)), 11, nb);
      } // (its count: a small pill under it, clear of its neighbours)
      if (pu < 1) text_center((int)hx, (int)(hy - 30 - pu * 22), with_alpha(ACC, (int)(255 * (1 - pu))), 16, "+1");
    }
    circle(W - 38, 30, 13, with_alpha(TEXT, a));
    circle(W - 38, 30, 11, RGBA(0, 0, 0, a));
    text_center(W - 38, 36, with_alpha(TEXT, a), 15, "i");
    if (vid && !vid_clip) {
      snprintf(vctl_title, sizeof vctl_title, "%s", it->name[0] ? it->name : it->file);
      snprintf(vctl_sub, sizeof vctl_sub, "%s", it->category ? it->category : "");
      vctl_can_save = 0;
      vctl_can_lock = 1;
      vctl_draw(vid, a, -1);
      vctl_can_lock = 0;
      uint64_t d = lv_video_duration(vid);
      // the loop's ends, the speed, and what the buttons do
      if (d && ab_a >= 0) rrect(VC_BAR_X + VC_BAR_W * fminf(1, ab_a / (float)d) - 2, VC_BAR_Y - 17, 4, 34, 2, with_alpha(ACC2, a));
      if (d && ab_b >= 0) rrect(VC_BAR_X + VC_BAR_W * fminf(1, ab_b / (float)d) - 2, VC_BAR_Y - 17, 4, 34, 2, with_alpha(ACC2, a));
      const int ha = (int)(a * (1 - vc_grow)); // (none while it's being moved along the bar)
      char hint[96];
      snprintf(hint, sizeof hint, "%s\u2190\u2192 next  \u00b7  \u2191 speed  \u00b7  \u2193 A-B loop",
               lv_video_speed(vid) == 200 ? "2\u00d7  \u00b7  " : lv_video_speed(vid) == 400 ? "4\u00d7  \u00b7  " : "");
      if (ha > 0) text_center(W / 2, H - 52, with_alpha(DIM, ha), 13, hint);
    }
  }

  if (vid && !vid_clip && is_frame && lv_video_buffering(vid)) dot_ring(W / 2, H / 2, 26, 8); // (a seek taking a moment)
  if (vid && !vid_clip) vctl_flash_draw();
  // --- the filmstrip: the ones either side, to jump to (with the controls; not over a video's bar) ---
  // (a video: the strip rides higher, over its title and bar, sliding up and back down as it goes)
  static float fs_lift;
  fs_lift += ((vid && !vid_clip ? 1.0f : 0.0f) - fs_lift) * ease(0.18f);
  if (chrome && details_y < 0.05f && nshown > 1 && !slideshow) {
    const float lift = fs_lift * 118;
    int a = frame_no + 30 > chrome_until ? (int)((chrome_until - frame_no) * 8) : 240;
    if (a > 240 || a < 0) a = 240;
    grad(0, H - 90, W, 90, RGBA(0, 0, 0, 255), 0, 90 * a / 300, 0);
    if (vid && !vid_clip) a = (int)(a * (1 - vc_grow)); // (the bar moved along: its own strip is there)
    // (the strip glides to the new one, the ones near the middle growing as they come to it, and the
    //  highlight gives a little bounce each time it lands on another)
    static float fs_pos = -100;
    static int fs_last = -1;
    static unsigned fs_changed;
    if (fs_pos < -50 || fabsf(fs_pos - vk) > 10) fs_pos = vk;
    if (fs_last != vk) { fs_last = vk; fs_changed = frame_no ? frame_no : 1; }
    fs_pos += (vk - fs_pos) * ease(0.2f);
    if (fabsf(fs_pos - vk) < 0.002f) fs_pos = vk;
    float pop = 0;
    if (fs_changed) {
      float u = (frame_no - fs_changed) / 24.0f;
      if (u >= 1) fs_changed = 0; else pop = sinf(u * 3.14159f) * (1 - u) * 0.12f;
    }
    // the highlight: in the middle, a rounded ring of the accent (a glow behind it), springing
    if (a > 0) {
      float hs = 66 * (1 + pop), hx = W / 2.0f - hs / 2, hy = H - 14 - 66 / 2.0f - hs / 2 - lift;
      rrect(hx - 7, hy - 7, hs + 14, hs + 14, 16, with_alpha(ACC, a * 50 / 255));
      rrect(hx - 3, hy - 3, hs + 6, hs + 6, 13, with_alpha(ACC, a));
    }
    int c0 = (int)floorf(fs_pos + 0.5f);
    for (int d = -7; a > 0 && d <= 7; d++) {
      int k = c0 + d;
      if (k < 0 || k >= nshown) continue;
      float off = k - fs_pos, dist = fminf(1, fabsf(off));
      float cx = W / 2.0f + off * 70, sz = 66 - 8 * dist;
      if (cx < -40 || cx > W + 40) continue;
      if (k == vk) sz *= 1 + pop;
      float x = cx - sz / 2, y = H - 14 - 66 / 2.0f - sz / 2 - (1 - dist) * 2 - lift;
      vita2d_texture *ft = thumb_of(shown[k]);
      int ta = (int)(a * (1 - 0.3f * dist) * (1 - fminf(1, fabsf(off) / 8) * 0.6f));
      if (ft) draw_cover_round(ft, x, y, sz, sz, 9, RGBA(255, 255, 255, ta));
      else rrect(x, y, sz, sz, 9, with_alpha(SURF2, ta));
      if (is_locked(shown[k])) rrect(x, y, sz, sz, 9, RGBA(14, 10, 14, 220));
      if (k != vk && in.tap && in.tap_x >= x && in.tap_x < x + sz && in.tap_y >= y && in.tap_y < y + sz) { sfx(SFX_TICK); show_item(k); return; }
    }
  }

  // --- the details, pulled up from below (as in the phone's full view) ---
  float target = details ? 1 : 0;
  details_y += (target - details_y) * ease(0.25f);
  if (details_y > 0.01f) {
    float top = H - details_y * 300;
    rrect(0, top, W, 330, 20, with_alpha(SURF, 250));
    rrect(W / 2 - 24, top + 8, 48, 5, 3, with_alpha(TEXT, 60));
    int ii = shown[vk];
    text_fit(30, top + 46, TEXT, 22, it->name[0] ? it->name : it->file, W - 420);
    // editing, as the phone does: the stars, the level dial, the category, the tags, delete
    // (↑↓ choose, ←→ change, ✕ for tags and delete; or touch)
    enum { E_STARS, E_LEVEL, E_CAT, E_TAGS, E_DELETE, E_SIMILAR, E_N };
    static int efocus;
    if (efocus == E_STARS) rrect(W - 400, top + 16, 110, 40, 10, SURF2);
    stars(ii, W - 390, top + 46, efocus == E_STARS);
    if (efocus == E_LEVEL) rrect(W - 190, top + 14, 170, 104, 10, SURF2);
    level_dial(ii, W - 105, top + 92, 62, efocus == E_LEVEL);
    char cl[96];
    snprintf(cl, sizeof cl, "\u2039 %s \u203a", it->category);
    int cw2 = text_w(15, cl) + 24;
    rrect(W - 400, top + 62, cw2, 28, 14, efocus == E_CAT ? ACC : SURF2);
    text(W - 388, top + 82, efocus == E_CAT ? RGBA(20, 12, 16, 255) : TEXT, 15, cl);
    if (hit(W - 400, (int)top + 62, cw2 / 2, 28)) { sfx(SFX_TOGGLE); set_category(ii, -1); }
    else if (hit(W - 400 + cw2 / 2, (int)top + 62, cw2 / 2, 28)) { sfx(SFX_TOGGLE); set_category(ii, 1); }
    int by = (int)top + 128; // (these under the dial and its name)
    rrect(W - 400, by, 100, 28, 14, efocus == E_TAGS ? ACC : SURF2);
    text_center(W - 350, by + 20, efocus == E_TAGS ? RGBA(20, 12, 16, 255) : TEXT, 14, "Edit tags");
    rrect(W - 292, by, 90, 28, 14, efocus == E_DELETE ? RGBA(220, 70, 80, 255) : SURF2);
    text_center(W - 247, by + 20, TEXT, 14, "Delete");
    rrect(W - 194, by, 104, 28, 14, efocus == E_SIMILAR ? ACC : SURF2);
    text_center(W - 142, by + 20, efocus == E_SIMILAR ? RGBA(20, 12, 16, 255) : TEXT, 14, "\u2248 Similar");
    int act = 0;
    if (hit(W - 194, by, 104, 28)) { efocus = E_SIMILAR; act = 1; }
    if (hit(W - 400, by, 100, 28)) { efocus = E_TAGS; act = 1; }
    if (hit(W - 292, by, 90, 28)) { efocus = E_DELETE; act = 1; }
    if (details) {
      if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
      if (in.pressed & SCE_CTRL_DOWN) efocus = (efocus + 1) % E_N;
      if (in.pressed & SCE_CTRL_UP) efocus = (efocus + E_N - 1) % E_N;
      int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
      if (d && efocus == E_STARS) { sfx(SFX_TOGGLE); int q = it->quality + d; set_int(ii, "quality", q < 1 ? 1 : q > 3 ? 3 : q); }
      if (d && efocus == E_LEVEL) { sfx(SFX_TICK); int l = it->nsfw + d; set_int(ii, "nsfw", l < 1 ? 1 : l > 10 ? 10 : l); }
      if (d && efocus == E_CAT) { sfx(SFX_TOGGLE); set_category(ii, d); }
      if ((in.pressed & SCE_CTRL_CROSS) || act) {
        if (efocus == E_TAGS && !ime_open) ime_start(4, "Tags (separated by spaces)", it->tags, 0);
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
            refilter();
            sel = 0; scroll = 0;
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
          if (delete_item(ii) == 0) {
            if (!nshown) { screen = S_LIBRARY; return; }
            show_item(k < nshown ? k : nshown - 1);
          }
          return;
        }
      }
    }
    char line[256];
    snprintf(line, sizeof line, "%s  ·  %s%s", it->category, is_video(it) ? "Video" : is_gif(it) ? "GIF" : "Picture", it->nsfw ? "  ·  NSFW" : "");
    text_fit(30, top + 78, DIM, 16, line, W - 440);
    if (it->width) {
      if (is_video(it)) snprintf(line, sizeof line, "%d × %d  ·  %d:%02d", it->width, it->height, (int)it->duration / 60, (int)it->duration % 60);
      else snprintf(line, sizeof line, "%d × %d", it->width, it->height);
      text(30, top + 104, FAINT, 15, line);
    }
    snprintf(line, sizeof line, "Seen %lld %s  ·  %lld %s  ·  added %.10s", lv_views_of(&vault, it), lv_views_of(&vault, it) == 1 ? "time" : "times",
             lv_likes_of(&vault, it), lv_likes_of(&vault, it) == 1 ? "heart" : "hearts", it->added);
    text(30, top + 130, FAINT, 15, line);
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
      if (hit((int)tx, (int)ty, w, 26)) {
        snprintf(query, sizeof query, "%s", s);
        close_viewer();
        cat = -1;
        refilter();
        sel = 0; scroll = 0;
        return;
      }
      tx += w + 6;
    }
    if (it->source[0] && ty < H - 40) text_fit(30, ty + 52, FAINT, 13, it->source, W - 60);
    if (in.touching && in.down_y > top && in.ty - in.down_y > 50) details = 0;
  }
}
