// Memory: which screen buffers are in use, and each part giving its memory back once left.
// (part of main.c's one translation unit: #included there, in order; see main.c)

// (which of the screen's buffers are in use: see screen_tex)
static int scr_shown(const vita2d_texture *v) {
  return v == big_tex || v == fade_tex || v == wv_tex || v == waside.t || v == lfly.tex || v == wfly.tex || v == vfine.t || v == wfine.t;
}
static int scr_cached(const vita2d_texture *v) { return bigc_tex[0] == v || bigc_tex[1] == v; }
static void scr_uncache(const vita2d_texture *v) { for (int c = 0; c < 2; c++) if (bigc_tex[c] == v) { bigc_tex[c] = NULL; bigc_item[c] = -1; } }

// ---------- each part of the app gives its memory back once it's been left ----------
// The parts each hold textures while they're used (the Browser's previews, up to 12 MB of sheets; the
// video browser's cards; the comics' covers and pages; Favourites' covers; the full views' screen
// buffers; Settings' colour wheel). Moving within a part keeps them; a part not seen for a minute,
// or sooner when memory runs short, lets them go (its lists stay: what's on screen is asked for
// again when it's back). So the parts don't add up: each is about what's on screen now.
enum { A_NONE, A_LIB, A_VIEWER, A_WEB, A_WEBVIEW, A_VIDEOS, A_COMICS, A_FAVS, A_SETTINGS, A_N };
#ifdef LV_DEBUG
static const char *const A_NAME[A_N] = {"", "library", "viewer", "browser", "full view", "videos", "comics", "favourites", "settings"};
#endif
static int area_of(int s) {
  switch (s) {
    case S_LIBRARY: case S_SHOW: case S_STATS: case S_CLEAN: case S_HEALTH: case S_DUPES: return A_LIB;
    case S_VIEWER: return A_VIEWER;
    case S_WEB: return A_WEB;
    case S_WEBVIEW: return A_WEBVIEW;
    case S_VIDEOS: case S_COMICS: return A_VIDEOS;
    case S_MANGA: case S_BOOK: case S_READER: return A_COMICS;
    case S_FAVS: return A_FAVS;
    case S_SETTINGS: return A_SETTINGS;
  }
  return A_NONE;
}
static unsigned char area_held[A_N];
static void scr_set_free(int set) {
  for (int k = set * 3; k < set * 3 + 3; k++) if (scr_buf[k]) { free_later(scr_buf[k]); scr_buf[k] = NULL; }
}
static void area_release(int a) {
  switch (a) {
    case A_LIB: // (only when memory is short: the Library's thumbnails, made again as it's scrolled)
      tray_release(&lib_tray); loops_free(0);
      pthread_mutex_lock(&mx); near_free(); pthread_mutex_unlock(&mx);
      break;
    case A_VIEWER: // (the Library's full view: the last picture, those kept either side of it, and the screen buffers they're in; a comic's pages)
      stage_drop(&big_in.s); fine_drop(&vfine);
      for (int c = 0; c < 2; c++) { release_tex(bigc_tex[c]); bigc_tex[c] = NULL; bigc_item[c] = -1; }
      release_tex(big_tex); big_tex = NULL; big_item = -1; big_lost = 1;
      release_tex(fade_tex); fade_tex = NULL;
      lc_forget();
      scr_set_free(0);
      break;
    case A_WEBVIEW: // (the Browser's full view: its picture went when it closed; the screen buffers)
      waside_drop();
      if (!wv_tex && !wv_in.t && !wfly.tex) scr_set_free(1);
      break;
    case A_WEB: // (the previews: whose they were is forgotten, so what's on screen is asked for again)
      tray_release(&web_tray); loops_free(1);
      break;
    case A_VIDEOS:
      epics_rest(1);
      break;
    case A_COMICS:
      tray_release(&mg_tray);
      mg_drop_pages();
      mg_low_drop();
      pg_shed();
      // (the strips' bands: a few MB of the heap; not while one's being cut: never a wait for it here)
      if (pthread_mutex_trylock(&strip_cut_mx) == 0) {
        pthread_mutex_lock(&strip_mx);
        for (int k = 0; k < 2; k++) strip_free(&strips[k]);
        pthread_mutex_unlock(&strip_mx);
        pthread_mutex_unlock(&strip_cut_mx);
      }
      break;
    case A_FAVS: fav_drop_textures(); tray_release(&fav_tray); break;
    case A_SETTINGS: if (wheel_tex) { free_later(wheel_tex); wheel_tex = NULL; } break;
  }
}
// Each frame: whether the threads may go on with what isn't wanted yet; and once the Library's been left for ten seconds, its
// pictures' memory given back
static void near_tick(void) { // (main.c)
  static unsigned seen;
  const int go = (screen == S_LIBRARY || !loaded_vault) && !lv_video_any();
  if (go != flag_get(far_go) && lock_now(&mx)) { flag_set(far_go, go); if (go) pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx); }
  if (screen == S_LIBRARY || screen == S_VIEWER || !loaded_vault) { seen = frame_no; return; }
  if (nnear && frame_no - seen > 600 && lock_now(&mx)) { near_free(); pthread_mutex_unlock(&mx); }
}
static unsigned area_frame[A_N]; // (the frame each part was last drawn in)
#ifdef LV_TESTKIT
static int test_lowmem;      // (the test kit's memory test: memory said to be short everywhere)
static unsigned tk_released; // (parts that gave their memory back, counted for its report)
#endif
static SceUID main_thread;
// Every part not on screen gives its memory back. Off screen 3 frames or more, its textures go at once
// (the GPU's done with them); else as usual, three frames on.
static int release_hidden(const char *why, int at_once) {
  int a = area_of(screen), n = 0;
  int linked = a == A_WEBVIEW ? (wv_back == S_VIDEOS ? A_VIDEOS : A_WEB) : (a == A_VIEWER || a == A_SETTINGS) ? A_LIB : a == A_COMICS && cb_on ? A_VIDEOS : screen == S_CLEAN ? A_VIEWER : -1; // (the clean-up shows the full view's picture, a comic of the catalogue's its poster)
  for (int k = A_LIB; k < A_N; k++) {
    if (k == a || k == linked || !area_held[k]) continue;
    free_backdate = at_once && drawn_no - area_frame[k] >= 3 ? 3 : 0;
    area_release(k);
    free_backdate = 0;
    area_held[k] = 0;
    n++;
    LOG("released %s (%s)\n", A_NAME[k], why);
  }
  // (and the video frames kept for the next video, ~30 MB of video memory, when no video has them)
  { int fu = 0, fc = 0; if (mem_free(&fu, &fc) == 0 && (size_t)fc < RESERVE_CDRAM + (32u << 20) && lv_video_pool_trim()) { n++; LOG("released the video frames (%s)\n", why); } }
  if (n && at_once) free_due(1);
  if (at_once) n += lots_shed();
#ifdef LV_TESTKIT
  tk_released += n;
#endif
  return n;
}
static int release_hidden_now(void) { return sceKernelGetThreadId() == main_thread && release_hidden("no room for a texture", 1) > 0; }
// whether memory is short: main memory, video memory or the heap within reach of their reserves
static int mem_short(size_t need) {
#ifdef LV_DEBUG
  // (debug builds: a file that says memory is always short, to test letting go on every screen)
  static int forced = -1;
  if (forced < 0) { SceIoStat st; forced = sceIoGetstat(DATA "/debug_lowmem.txt", &st) >= 0; }
  if (forced) return 1;
#endif
#ifdef LV_TESTKIT
  if (test_lowmem) return 1;
#endif
  int fu = 0, fc = 0;
  return (mem_free(&fu, &fc) == 0 && ((size_t)fu < RESERVE_USER + need || (size_t)fc < RESERVE_CDRAM + need)) || !heap_room(need);
}
// Room for something big about to be made (a video's player, a picture at twice the screen): the
// parts not on screen let go first, if it's needed
static void make_room(size_t need) { if (mem_short(need)) release_hidden("making room", 1); }
// Every frame: the part on screen is noted. The others keep what they hold (held, not drawn, it costs
// nothing) until memory is short; then they let it go, and get it again when they're back.
// What the screen shown keeps just in case: the pictures either side in the full view, the Browser's
// picture fetched ahead and the one kept behind. Made again (or fetched) when they're wanted.
static void shed_here(void) {
  for (int c = 0; c < 2; c++) { if (bigc_tex[c]) release_tex(bigc_tex[c]); bigc_tex[c] = NULL; bigc_item[c] = -1; }
  web_shed(); loops_short();
  pthread_mutex_lock(&mx); near_free(); pthread_mutex_unlock(&mx);
  turns_free();
  lv_video_pool_trim();
  free_due(1); lots_shed();
  LOG("lean: the screen shown let go of what it kept ahead\n");
#ifdef LV_TESTKIT
  tk_released++;
#endif
}
static void janitor(void) {
  int a = area_of(screen);
  area_held[a] = 1; area_frame[a] = drawn_no;
  // (a video of 1080p being opened, for which there isn't the video memory yet. What's let go of is gone a few frames on)
  static unsigned made;
  const uint32_t wants = lv_video_wants();
  if (!wants) made = 0;
  else if (!made) { made = drawn_no | 1; release_hidden("making room for a video", 1); if (mem_short(wants)) shed_here(); }
  else if (drawn_no - made >= 5) { made = 0; lv_video_made_room(); }
  if (!every(10)) return; // (six times a second)
  drive_reap(); decor_rest();
  if (!mem_short(24u << 20)) return;
  // (there are some megabytes yet: what's let go of goes a little each frame. All of it at once, just as the page
  //  that's come needs the room, was a screen or two missed)
  if (release_hidden("memory short", 0) || npending > 2) return;
  // (still short with the rest let go: the screen shown keeps only what it draws, and lean for a while)
  if (mem_short(24u << 20)) { int was = lean(); lean_until = frame_no + 600; if (!was) shed_here(); }
}
