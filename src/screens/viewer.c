// The full view: opening videos off the drawing thread, showing an item, its resolution badge.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the full view -----
static int vk;           // position in shown
static int slideshow;
static int slide_next_k(void) {
  if (nshown < 2 || vk < 0 || vk >= nshown) return -1;
  if (ss.on) return ss.qstage == stage_now() && ss.qpos < ss.qn && ss.q[ss.qpos] < nshown ? ss.q[ss.qpos] : -1; // (session_pick's next, unless the stage changes first)
  if (cfg.shuffle) {
    if (ss_pre_for != vk || ss_pre_k < 0 || ss_pre_k >= nshown || ss_pre_k == vk) { do ss_pre_k = (int)(rnd() % nshown); while (ss_pre_k == vk); ss_pre_for = vk; }
    return ss_pre_k;
  }
  return (vk + 1) % nshown;
}
static unsigned slide_at;
static float zoom = 1, pan_x, pan_y;
static int details;      // the details sheet, pulled up like the phone's
static float details_y;  // 0 hidden .. 1 up
static Spring details_sp, view_chrome; // (the controls: how much they're there)
static unsigned chrome_until;
static LvVideo *vid;
static int vid_item = -1, vid_clip;
static int64_t ab_a = -1, ab_b = -1; // the A-B loop (ms; -1: not set)
static unsigned show_no;             // (one more each time something's opened in a full view, or gone on to)
static int64_t resume_to = -1;       // Continue watching: where to go once the video is open
static float mo_x, mo_y;             // the slide's motion: which way it drifts (-1..1)
static unsigned heart_at;            // (a double tap's heart, shown big for a moment)
static unsigned view_started;
static int tall_top;   // (a tall page just shown: it starts at its top)
static float tall_v;   // (and a flick keeps it moving)

// A video is closed at the start of the next frame, not in the middle of one: the frame being put
// together may already draw its picture, which lives in the player's own memory.
static LvVideo *closing[8];
static int nclosing;
static void video_close_later(LvVideo *v) {
  if (!v) return;
  if (nclosing < 8) closing[nclosing++] = v;
  // (eight in one frame can't happen; if it did, a leak is better than a crash)
}
// (closed on a thread of their own: a software player's threads take a while to stop, and the screen
// mustn't wait for them; it waits three frames first, so the GPU is surely done with the last picture)
typedef struct { LvVideo *v; int64_t at_us; } CloseItem;
static CloseItem to_close[16];
static int nto_close, closer_on;
static pthread_mutex_t cmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ccv = PTHREAD_COND_INITIALIZER;
// ...and videos are opened there too (opening a file, reading its streams, starting its decoder: too
// slow for the drawing thread): the full view asks, shows the thumbnail meanwhile, and takes the player
// when it's ready, if it's still for the same picture (vopen_gen).
static struct { char path[800], clip[800]; int loop, how, web, post; uint8_t key[32]; int has_key, gen; LvGrow *grow; } vopen_job; // (how: as lv_video_open_as; grow: a Browser video's download, played as it comes)
enum { OPEN_USUAL, OPEN_SYS, OPEN_SOFT, OPEN_QUICK };
static LvGrow *vopen_on; // (the one being opened now: it can be waiting for its first bytes, until it's told to stop)
static volatile int vopen_want, vopen_gen, vopen_ready_gen = -1, vopen_ready_clip, vopen_ready_web, vopen_ready_post = -1, vopen_fail_gen = -1, vopen_fail_web;
static LvVideo *volatile vopen_ready;
static void vid_trail(const char *fmt, ...); // (web.c: the video trail on the card)
static int on_card(const char *path) { SceIoStat st; return path[0] && sceIoGetstat(path, &st) >= 0; } // (never on the drawing thread: 1 to 10 ms)
static void *closer_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  (void)arg;
  for (;;) {
    int left = lv_video_reap(); // (closed before, with a thread still busy: looked at again until it's gone)
    pthread_mutex_lock(&cmx);
    while (!nto_close && !vopen_want) {
      if (!left) { pthread_cond_wait(&ccv, &cmx); continue; }
      struct timespec until;
      clock_gettime(CLOCK_REALTIME, &until);
      until.tv_nsec += 200000000;
      if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
      pthread_cond_timedwait(&ccv, &cmx, &until);
      pthread_mutex_unlock(&cmx);
      left = lv_video_reap();
      pthread_mutex_lock(&cmx);
    }
    // Always drain closed players BEFORE opening a new one (SceVideodec and sceAvPlayer are single-instance).
    if (nto_close) {
      CloseItem c = to_close[--nto_close];
      pthread_mutex_unlock(&cmx);
      int64_t wait_us = 50000LL - (int64_t)(sceKernelGetProcessTimeWide() - c.at_us);
      if (wait_us > 0 && wait_us <= 50000LL) sceKernelDelayThread((SceUInt)wait_us);
      lv_video_close(c.v);
      continue;
    }
    typeof(vopen_job) j = vopen_job;
    vopen_want = 0;
    lv_video_unwanted(0);
    vopen_on = j.grow;
    if (j.grow) j.grow->stop = 0;
    pthread_mutex_unlock(&cmx);
    int clip = 0;
    const uint8_t *key = j.has_key ? j.key : NULL;
    LvVideo *v = j.grow || on_card(j.path) ? lv_video_open_as(j.path, key, j.grow, j.loop, j.how) : NULL;
    if (!v && on_card(j.clip)) { v = lv_video_open_as(j.clip, key, NULL, 1, j.how); clip = 1; }
    if (j.web) vid_trail("open %s (way %d): %s %dx%d", j.path, j.how, v ? "ok" : "FAILED", v ? lv_video_width(v) : 0, v ? lv_video_height(v) : 0);
    memset(j.key, 0, sizeof j.key);
    pthread_mutex_lock(&cmx);
    vopen_on = NULL;
    if (!v && j.gen == vopen_gen) { vopen_fail_web = j.web; flag_set(vopen_fail_gen, j.gen); } // (nothing to play: the spinner stops)
    if (v && j.gen == vopen_gen && !vopen_ready) { vopen_ready = v; vopen_ready_gen = j.gen; vopen_ready_clip = clip; vopen_ready_web = j.web; vopen_ready_post = j.post; v = NULL; }
    pthread_mutex_unlock(&cmx);
    if (v) lv_video_close(v); // (too late: another picture by now)
  }
  return NULL;
}
static int vopen_how_next; // (the next open: in one of the other ways)
static void videos_close_now(void);
static void closer_start(void);
static void lib_preview_drop(void);
static void loops_yield(void); // (app/loops.c)
static int lp_opening; // (the Library's preview asking: it doesn't drop itself)
static void video_open_async_ex(const char *path, const char *clip, int loop, int web, int post, int how, LvGrow *grow) {
  if (!lp_opening) lib_preview_drop(); // (one player at a time: the Library's preview goes first)
  loops_yield();
  flights_let_go();                    // (and one still on its way home with its picture)
  { uint32_t need = lv_video_room(how == OPEN_SYS); if (need) make_room(need); } // (nothing, mostly: a player's memory is its own (media/vmem.h))
  videos_close_now();  // (flush any video_close_later calls so closer_main drains them before opening)
  closer_start();
  pthread_mutex_lock(&cmx);
  vopen_gen++;
  if (vopen_on) vopen_on->stop = 1;
  lv_video_unwanted(1); // (the one being opened, if one is)
  snprintf(vopen_job.path, sizeof vopen_job.path, "%s", path ? path : "");
  snprintf(vopen_job.clip, sizeof vopen_job.clip, "%s", clip ? clip : "");
  vopen_job.loop = loop;
  vopen_job.how = how;
  vopen_job.web = web;
  vopen_job.grow = grow;
  vopen_job.post = post;
  vopen_job.has_key = !web && vault.has_key;
  if (vopen_job.has_key) memcpy(vopen_job.key, vault.key, 32);
  vopen_job.gen = vopen_gen;
  vopen_want = 1;
  pthread_cond_signal(&ccv);
  pthread_mutex_unlock(&cmx);
}
static void video_open_async(const char *path, const char *clip, int loop) {
  const int how = vopen_how_next;
  vopen_how_next = 0;
  video_open_async_ex(path, clip, loop, 0, -1, how, NULL);
}
static void web_video_open_async(const char *path, LvGrow *g, int loop, int post, int how) {
  video_open_async_ex(path, NULL, loop, 1, post, how, g);
}
// (a player opened for a picture no longer shown, or not yet taken: let go)
static void video_open_cancel(void) {
  pthread_mutex_lock(&cmx);
  vopen_gen++;
  vopen_want = 0;
  if (vopen_on) vopen_on->stop = 1;
  lv_video_unwanted(1);
  LvVideo *v = vopen_ready;
  vopen_ready = NULL;
  pthread_mutex_unlock(&cmx);
  if (v) video_close_later(v);
}
// ---- the Library's preview of the video under the cursor ----
// Rested on a video for half a second: its preview clip (the small loop the PC makes, _app/clips) or,
// with none, the video itself, muted, five seconds from a little way in played round and round; faded
// in over the card. The cursor moving on: it fades out and is let go. Opened on the same thread as the
// full view's videos (one player at a time, never on the drawing thread); none in Battery saver.
static LvVideo *lp_vid, *lp_old;
static int lp_item = -1, lp_old_item = -1, lp_gen = -1, lp_clip; // (lp_gen -1: nothing asked, -2: nothing to play)
static unsigned lp_since, lp_show_at, lp_old_at, lp_seek_at;
static float lp_old_a;
static int64_t lp_start = -1;
static void lib_preview_drop(void) {
  if (lp_gen >= 0) video_open_cancel();
  lp_gen = -1;
  if (lp_vid) { video_close_later(lp_vid); lp_vid = NULL; }
  if (lp_old) { video_close_later(lp_old); lp_old = NULL; }
  lp_item = lp_old_item = -1;
}
static int lib_preview_on(void) { return lp_vid != NULL || lp_gen >= 0; }
static int loops_wait;
static void lib_preview_tick(int item) {
  if (cfg.eco || item >= vault.n) item = -1;
  if (item != lp_item) {
    if (lp_gen >= 0) video_open_cancel();
    lp_gen = -1;
    if (lp_vid) { // (the one shown fades out where it was)
      if (lp_old) video_close_later(lp_old);
      lp_old_a = lp_show_at ? run(lp_show_at, 14) : 0;
      lp_old = lp_vid; lp_old_item = lp_item; lp_old_at = now_at(); lp_vid = NULL;
    }
    lp_item = item; lp_since = frame_no; lp_show_at = 0;
  }
  if (lp_old && frame_no - lp_old_at >= 12) { video_close_later(lp_old); lp_old = NULL; lp_old_item = -1; }
  if (loops_wait && lp_gen == -1 && !lp_vid) lp_since = frame_no;
  if (lp_item >= 0 && lp_gen == -1 && !lp_vid && !lp_old && frame_no - lp_since >= 30) {
    LvItem *it = &vault.items[lp_item];
    char clip[800];
    const char *own = is_video(it) ? it->path : NULL;
    lp_clip = lv_clip_name(&vault, it, clip, sizeof clip); // (the clip first; if it isn't there after all, the video itself)
    if (lp_clip || own) {
      lp_opening = 1;
      video_open_async_ex(lp_clip ? clip : own, lp_clip ? own : NULL, 1, 0, -1, OPEN_QUICK, NULL); // (as it is, or not at all: nothing's made ready for a look)
      lp_opening = 0;
      lp_gen = vopen_gen; lp_start = -1;
    } else lp_gen = -2;
  }
  if (lp_gen >= 0) { // (ready: taken, muted)
    pthread_mutex_lock(&cmx);
    if (vopen_ready && vopen_ready_gen == lp_gen) { lp_vid = vopen_ready; vopen_ready = NULL; if (vopen_ready_clip) lp_clip = 0; }
    int failed = vopen_fail_gen == lp_gen;
    pthread_mutex_unlock(&cmx);
    if (lp_vid) { lp_gen = -1; lv_video_set_volume(lp_vid, 0); }
    else if (failed) lp_gen = -2;
  }
  if (lp_vid && !lp_clip) { // (the video itself: five seconds from a tenth of the way in, round and round)
    uint64_t dur = lv_video_duration(lp_vid);
    if (lp_start < 0 && dur > 0) { lp_start = dur > 20000 ? (int64_t)(dur / 10) : 0; if (lp_start) lv_video_seek(lp_vid, lp_start); lp_seek_at = frame_no; }
    else if (lp_start >= 0 && (int64_t)lv_video_pos(lp_vid) > lp_start + 5000) { lv_video_seek(lp_vid, lp_start); }
  }
}
// (over a card as it's drawn: the preview, if it's this card's; round: the chosen card's corners)
static void lib_preview_draw(int i, float x, float y, float w, float h, int round) {
  LvVideo *v = NULL; float a = 0;
  if (i == lp_item && lp_vid && round) { // (only ever on the card the cursor is on)
    int ready = lp_clip || (lp_start >= 0 && frame_no - lp_seek_at > 8); // (the seek done before it shows)
    // (frames really coming: its length known and its clock moving, the seek's first picture here; a broken
    //  file leaves the card as it was. Its frames are taken meanwhile, not drawn: the H.264 player only
    //  moves on as they're taken, and with none taken its position stayed 0 and the preview never showed)
    if (!ready || lv_video_width(lp_vid) < 1 || lv_video_failed(lp_vid) || lv_video_duration(lp_vid) == 0 || lv_video_pos(lp_vid) == 0 || lv_video_seeking(lp_vid)) {
      if (ready && !lv_video_failed(lp_vid)) lv_video_frame(lp_vid);
      return;
    }
    if (!lp_show_at) lp_show_at = now_at();
    v = lp_vid; a = run(lp_show_at, 14);
  } else if (i == lp_old_item && lp_old && lp_old_a > 0) { v = lp_old; a = lp_old_a * (1 - run(lp_old_at, 12)); }
  if (!v || a <= 0) return;
  vita2d_texture *t = lv_video_frame(v);
  if (!t) return;
  a = cv_soft(a);
  cover_src_w = lv_video_width(v); cover_src_h = lv_video_height(v);
  unsigned tint = RGBA(255, 255, 255, (int)(255 * a));
  if (round) { round_exp = 2; draw_cover_round(t, x, y, w, h, 11.2f, tint); round_exp = 3.5f; }
  else draw_cover(t, x, y, w, h, tint);
  cover_src_w = cover_src_h = 0;
}
static void closer_start(void) {
  if (closer_on) return;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024); // (it opens videos: FFmpeg wants room)
  closer_on = pthread_create(&t, &at, closer_main, NULL) == 0 ? 1 : -1;
}
static void videos_close_now(void) {
  if (!nclosing) return;
  closer_start();
  pthread_mutex_lock(&cmx);
  int64_t now = (int64_t)sceKernelGetProcessTimeWide();
  for (int k = 0; k < nclosing; k++) {
    if (closer_on == 1 && nto_close < 16) to_close[nto_close++] = (CloseItem){closing[k], now};
    else { pthread_mutex_unlock(&cmx); vita2d_wait_rendering_done(); lv_video_close(closing[k]); pthread_mutex_lock(&cmx); }
  }
  nclosing = 0;
  pthread_cond_signal(&ccv);
  pthread_mutex_unlock(&cmx);
}
static void video_open_cancel(void);
// Where a real video was left, for next time (as the PC: after 20 s; forgotten near the end). None for one of a minute
// or less
static int goes_on_len(double secs); // (library_tools.c)
static void resume_note(void) {
  if (!vid || vid_clip || vid_item < 0 || vid_item >= vault.n || resume_to >= 0) return;
  uint64_t pos = lv_video_pos(vid), dur = lv_video_duration(vid);
  if (dur > 0 && !goes_on_len(dur / 1000.0)) { if (resume_of(&vault.items[vid_item])) resume_set(&vault.items[vid_item], 0); }
  else if (dur > 0 && pos > dur * 95 / 100) resume_set(&vault.items[vid_item], 0);
  else if (pos > 20000) resume_set(&vault.items[vid_item], (int)(pos / 1000));
}
static void stop_video(void) {
  video_open_cancel();
  if (vid) {
    resume_note();
    video_close_later(vid);
    vid = NULL;
  }
  vid_item = -1;
  ab_a = ab_b = -1;
  resume_to = -1;
}
static void account_time(void) {
  if (view_started && vk < nshown) {
    double secs = (frame_no - view_started) / 60.0;
    lv_add_seconds(&vault, &vault.items[shown[vk]], secs);
  }
  view_started = 0;
}
static int lib_reading_comic(void), lc_comes(void); // (reader.c)
static void film_opens(int k); // (filmstrip.c)
static void view_anew(void) { zoom = 1; pan_x = pan_y = 0; tall_top = 1; tall_v = 0; fine_drop(&vfine); } // (another one: whole, from its top)
static void show_item(int k) {
  account_time();
  stop_video();
  if (nshown == 0) return;
  int dir = k < vk ? -1 : 1;
  k = (k % nshown + nshown) % nshown;
  for (int n = 0; n < nshown && is_locked(shown[k]); n++) k = ((k + dir) % nshown + nshown) % nshown;
  if (is_locked(shown[k])) return;
  film_opens(k);
  vk = k; show_no++;
  LvItem *it = &vault.items[shown[vk]];
  view_anew();
  mo_x = (rnd() % 2001) / 1000.0f - 1; mo_y = (rnd() % 2001) / 1000.0f - 1;
  char now[40];
  now_iso(now, sizeof now);
  lv_viewed(&vault, it, now);
  view_started = frame_no;
  slide_at = frame_no;
  // a video: its own file, or if that can't be played its preview clip; a GIF: its clip
  if (is_video(it) || is_gif(it)) {
    char clip[800];
    int can = is_video(it) && it->path;
    int has_clip = lv_clip_name(&vault, it, clip, sizeof clip);
    if (can || has_clip) video_open_async(can ? it->path : NULL, has_clip ? clip : NULL, 1); // (the Library's videos always go round and round)
    else vopen_fail_gen = vopen_gen; // (nothing here plays it)
  }
  if (!lib_reading_comic()) ask_big(shown[vk]); else big_lost = 1; // (a comic's page: the reader asks for it; should it be shown here after all, it's asked for then)
}
// The full views' back button (the Library's and the Browser's): a round glass button with the back
// arrow, big enough for a thumb, the whole corner answering a tap
// (the full view's top row at the right: the Viewing button, the heart, the details' i; evenly apart,
//  the heart on the same line as the others)
#define VH_HEART_X (W - 38 - 13 - 18 - 25) // (i's left edge, a gap, the heart's radius)
#define VH_HEART_Y 30
#define VH_VIEW_RX (VH_HEART_X - 25 - 16)  // (the Viewing button ends a gap before the heart)
static void fv_back_draw(int a) {
  circle(38, 34, 25, with_alpha(RGBA(0, 0, 0, 255), a * 90 / 255));
  circle(38, 34, 23, with_alpha(mix_col(SURF2, ACC, 0.18f), a * 215 / 255));
  gloss(38, 34, 23, with_alpha(TEXT, a / 7)); // (light from above)
  icon("back", 37, 34, with_alpha(TEXT, a));
}
static int fv_back_hit(void) { return in.tap && in.tap_x < 70 && in.tap_y < 82; }
// A picture's (or video's) resolution as a rank, by its pixels against the usual sizes:
//   S+ 4K and up (8.3 MP)  ·  S 1440p and up, gold  ·  A+ about 1080p or a little over  ·  A a little
//   under 1080p, green  ·  B+ about 720p, blue  ·  B  ·  C+  ·  C small, pink
static const char *res_rank(int w, int h, unsigned *col) {
  long long px = (long long)w * h;
  if (px >= 8000000) { *col = RGBA(255, 214, 102, 255); return "S+"; }
  if (px >= 3600000) { *col = RGBA(232, 185, 49, 255); return "S"; }
  if (px >= 1900000) { *col = RGBA(110, 214, 140, 255); return "A+"; }
  if (px >= 1300000) { *col = RGBA(76, 195, 107, 255); return "A"; }
  if (px >= 850000) { *col = RGBA(90, 160, 240, 255); return "B+"; }
  if (px >= 480000) { *col = RGBA(74, 128, 214, 255); return "B"; }
  if (px >= 220000) { *col = RGBA(240, 120, 165, 255); return "C+"; }
  *col = RGBA(232, 93, 138, 255); return "C";
}
// (the rank in a squircle beside the back button: its colour, a glassy top; S+ with a shine running
//  across it)
static unsigned res_info_at, res_drawn_at; // (the ranks box: open since; the badge last drawn)
// (a tap for the badge: on it or its label, the ranks explained; while they show, any tap closes them)
static int res_info_tap(void) {
  if (!in.tap) return 0;
  if (res_info_at) { res_info_at = 0; sfx(SFX_CLOSE); return 1; }
  if (in.tap_x >= 70 && in.tap_x < 216 && in.tap_y < 58) { res_info_at = now_at(); sfx(SFX_OPEN); return 1; }
  return 0;
}
static int res_rel; // (the Library's badge: ranked against the vault's biggest picture, not the usual sizes)
static long long vault_max_px(void) {
  static long long mx; static int at_n = -1;
  if (at_n != vault.n) { mx = 0; for (int i = 0; i < vault.n; i++) { long long p = (long long)vault.items[i].width * vault.items[i].height; if (p > mx) mx = p; } at_n = vault.n; }
  return mx;
}
static void res_badge(int w, int h, int a) {
  if (w <= 0 || h <= 0) return;
  unsigned c;
  long long mx = res_rel ? vault_max_px() : 0;
  float boost = mx > 0 && mx < 8000000 ? 8000000.0f / mx : 1;
  const char *r = res_rank((int)(w * sqrtf(boost)), (int)(h * sqrtf(boost) + 0.5f), &c);
  float x = 74, y = 16, bw = 46, bh = 34;
  rrect(x - 1, y + 2, bw + 2, bh, 12, with_alpha(RGBA(0, 0, 0, 255), a * 80 / 255));
  rrect(x, y, bw, bh, 12, with_alpha(c, a));
  sheen(x, y, bw, bh, 12, 1, 0.6f, a * 100 / 255);
  const float sx = (frame_no % 260) * 1.6f - 30;
  if (r[0] == 'S' && r[1] == '+' && sx < bw + 30) { // (a shine sweeping across, now and then)
    live();
    const float from = fmaxf(3, sx), mid = fminf(bw - 3, fmaxf(3, sx + 8)), to = fminf(bw - 3, sx + 16);
    const unsigned white = RGBA(255, 255, 255, 255);
    if (mid > from) grad(x + from, y + 3, mid - from, bh - 6, white, (int)(a * 110 * (from - sx) / 8 / 255), (int)(a * 110 * (mid - sx) / 8 / 255), 1);
    if (to > mid) grad(x + mid, y + 3, to - mid, bh - 6, white, (int)(a * 110 * (sx + 16 - mid) / 8 / 255), (int)(a * 110 * (sx + 16 - to) / 8 / 255), 1);
  }
  text_center((int)(x + bw / 2), (int)(y + 24), with_alpha(RGBA(24, 16, 20, 255), a), 18, r);
  // (what it is, beside it: "Quality" and its size; a tap on either opens the ranks explained)
  char sz[32];
  snprintf(sz, sizeof sz, "%d \xc3\x97 %d", w, h);
  { int lw = text_w(11, sz), qw = text_w(12, "Quality"); if (qw > lw) lw = qw;
    rrect(x + bw + 3, y, lw + 12, bh, 9, with_alpha(RGBA(0, 0, 0, 255), a * 70 / 255)); } // (a dim plate: readable on a bright picture)
  text((int)(x + bw + 8), (int)y + 14, with_alpha(TEXT, a), 12, "Quality");
  text((int)(x + bw + 8), (int)y + 29, with_alpha(TEXT, a * 170 / 255), 11, sz);
  static Spring box; // (the ranks: how far they've come down)
  if (res_drawn_at + 1 < drawn_no) { res_info_at = 0; box = (Spring){0, 0}; } // (the controls were hidden: closed with them)
  res_drawn_at = drawn_no;
  const float down = spring(&box, res_info_at != 0, res_info_at ? 0.32f : 0.4f, res_info_at ? 0.78f : 1, 0.004f);
  if (down <= 0.01f) return;
  static const struct { const char *r, *what; } RKREL[8] = {
    {"S+", "your biggest"}, {"S", "near your biggest"}, {"A+", "over half of it"}, {"A", "about half"},
    {"B+", "about a third"}, {"B", "about a fifth"}, {"C+", "a tenth or so"}, {"C", "smaller still"}};
  static const struct { const char *r, *what; } RK[8] = {
    {"S+", "4K and up"}, {"S", "1440p and up"}, {"A+", "about 1080p"}, {"A", "a little under 1080p"},
    {"B+", "about 720p"}, {"B", "under 720p"}, {"C+", "small"}, {"C", "very small"}};
  const int ba = a, bx = (int)x, by = (int)(y + bh + 8), bw2 = 236, bh2 = 40 + 8 * 20;
  GROUP(0, 0, 0.72f + 0.28f * down, x + 24, by - 6, down);
  rrect(bx, by, bw2, bh2, 10, RGBA(0, 0, 0, ba * 150 / 255));
  rrect(bx + 1, by + 1, bw2 - 2, 26, 9, with_alpha(TEXT, ba / 16));
  text(bx + 12, by + 22, with_alpha(TEXT, ba), 13, res_rel ? "Quality: against your biggest" : "Quality: by its resolution");
  for (int k = 0; k < 8; k++) {
    unsigned kc;
    static const int px[8] = {3840 * 2160, 2560 * 1440, 1920 * 1080, 1280 * 1024, 1280 * 720, 800 * 600, 640 * 400, 1};
    res_rank(px[k], 1, &kc);
    int ry = by + 34 + k * 20, on = !strcmp(RK[k].r, r);
    const float in_ = res_info_at ? cv_out3(run(res_info_at + 2 + k * 2, 16)) : 1;
    GROUP(-14 * (1 - in_), 0, 1, 0, 0, in_);
    if (on) rrect(bx + 6, ry, bw2 - 12, 19, 6, with_alpha(TEXT, ba / 8));
    rrect(bx + 12, ry + 2, 30, 15, 5, with_alpha(kc, ba));
    text_center(bx + 27, ry + 14, with_alpha(RGBA(24, 16, 20, 255), ba), 11, RK[k].r);
    text(bx + 52, ry + 14, with_alpha(TEXT, on ? ba : ba * 190 / 255), 12, res_rel ? RKREL[k].what : RK[k].what);
  }
}
static void fmt_time(uint64_t ms, char *o, size_t n);
static unsigned resumed_at; static char resumed_msg[48]; // (a video carried on from where it was stopped: when, and from where)
static unsigned beat_at; // (a heart just given: the screen's pink beat, since)
// "Similar to this": the two tags of these that say most what it is: specific ones (a character, a
// series: long, with underscores or brackets) before generic ones, never the generic ones of a list,
// never one already searched for (exclude). out: "a b", or "" when there's none.
static void similar_tags(const char *tags, const char *exclude, char *out, size_t cap) {
  static const char *const GENERIC[] = {"1girl", "1boy", "2girls", "solo", "highres", "absurdres", "video", "animated", "sound", "tagme",
    "mp4", "webm", "gif", "nude", "sex", "penis", "pussy", "breasts", "large_breasts", "nipples", "hentai", "anime", "uncensored", "censored",
    "english", "japanese", "translated", "commentary", "3d", "2d", "looking_at_viewer", "blush", "smile", "open_mouth", NULL};
  char b[2048], best[2][64] = {"", ""};
  int score[2] = {-1, -1};
  snprintf(b, sizeof b, "%s", tags ? tags : "");
  for (char *s = strtok(b, " "); s; s = strtok(NULL, " ")) {
    size_t n = strlen(s);
    if (n < 3 || n > 60 || strchr(s, ':')) continue;
    int skip = 0;
    for (int g = 0; GENERIC[g] && !skip; g++) skip = !strcasecmp(s, GENERIC[g]);
    if (skip || (exclude && strcasestr(exclude, s))) continue;
    int sc = (int)n + (strchr(s, '(') ? 20 : 0) + (strchr(s, '_') ? 6 : 0);
    if (sc > score[0]) { score[1] = score[0]; memcpy(best[1], best[0], 64); score[0] = sc; snprintf(best[0], 64, "%s", s); }
    else if (sc > score[1]) { score[1] = sc; snprintf(best[1], 64, "%s", s); }
  }
  snprintf(out, cap, "%s%s%s", best[0], best[1][0] ? " " : "", best[1]);
}
