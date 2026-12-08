// Memory: which screen buffers are in use, and each part giving its memory back once left.
// (part of main.c's one translation unit: #included there, in order; see main.c)

// (which of the screen's buffers are in use: see screen_upload)
static int scr_shown(const vita2d_texture *v) { return v == big_tex || v == fade_tex || v == wv_tex; }
static int scr_cached(const vita2d_texture *v) {
  for (int c = 0; c < 2; c++) if (bigc_tex[c] == v) return 1;
  for (int k = 0; k < 3; k++) if (lc_cache[k].t == v) return 1;
  return 0;
}
static void scr_uncache(const vita2d_texture *v) {
  for (int c = 0; c < 2; c++) if (bigc_tex[c] == v) { bigc_tex[c] = NULL; bigc_item[c] = -1; }
  for (int k = 0; k < 3; k++) if (lc_cache[k].t == v) { lc_cache[k].t = NULL; lc_cache[k].item = -1; }
}

// ---------- each part of the app gives its memory back once it's been left ----------
// The parts each hold textures while they're used (the Browser's previews, 16 MB of atlases; the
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
    case S_VIDEOS: return A_VIDEOS;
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
    case A_LIB: { // (only when memory is short: the Library's thumbnails, made again as it's scrolled)
      pthread_mutex_lock(&mx);
      for (int k = 0; k < SLOTS; k++) {
        int i = slots[k].item;
        if (i >= 0 && i < vault.n && tstate && tstate[i] == 2) { tstate[i] = 0; slot_of[i] = -1; }
        slots[k].tex = NULL; slots[k].item = -1; slots[k].used = 0;
      }
      pthread_mutex_unlock(&mx);
      for (int k = 0; k < SLOTS / CELLS_PER_ATLAS; k++) if (atlas[k]) { free_later(atlas[k]); atlas[k] = NULL; }
      break;
    }
    case A_VIEWER: // (the Library's full view: the last picture, the one before it, a comic's pages, the screen buffers)
      release_tex(big_tex); big_tex = NULL; big_item = -1; big_hi_item = -1;
      release_tex(fade_tex); fade_tex = NULL;
      lc_forget();
      scr_set_free(0);
      break;
    case A_WEBVIEW: // (the Browser's full view: its picture went when it closed; the screen buffers)
      if (!wv_tex) scr_set_free(1);
      break;
    case A_WEB: {
      // (the previews' four atlases: who had a cell is forgotten, so what's on screen is asked again)
      pthread_mutex_lock(&wmx);
      for (int k = 0; k < WSLOTS; k++) {
        int p = wslots[k].post;
        if (p >= 0 && p < nposts && wstate && wstate[p] == 2) { wstate[p] = 0; wslot_of[p] = -1; }
      }
      web_clear_textures();
      pthread_mutex_unlock(&wmx);
      for (int k = SLOTS / CELLS_PER_ATLAS; k < ATLASES; k++) if (atlas[k]) { free_later(atlas[k]); atlas[k] = NULL; }
      break;
    }
    case A_VIDEOS:
      pthread_mutex_lock(&vbmx);
      for (int r = 0; r < VB_ROWS; r++)
        for (int k = 0; k < VB_PER; k++) {
          if (vrows[r].tex[k]) { release_tex(vrows[r].tex[k]); vrows[r].tex[k] = NULL; }
          if (vrows[r].ts[k] == 2) vrows[r].ts[k] = 0;
        }
      pthread_mutex_unlock(&vbmx);
      if (vb_hero) { release_tex(vb_hero); vb_hero = NULL; vb_hero_state = 0; }
      vb_kept_drop(); // (the last source's, kept: its cells are going with the atlases)
      pool_release(&pool_cards);

      break;
    case A_COMICS:
      for (int k = 0; k < MG_TEX; k++) {
        if (!mg.tex[k]) continue;
        int b = mg.tex_book[k];
        if (mg.cstate && b >= 0 && b < mg.nbooks && mg.cstate[b] == 2) mg.cstate[b] = 0;
        release_tex(mg.tex[k]); mg.tex[k] = NULL; mg.tex_book[k] = -1;
      }
      for (int k = 0; k < 3; k++) { release_tex(mg.ptex[k]); mg.ptex[k] = NULL; mg.ptex_page[k] = -1; }
      pool_release(&pool_covers);
      // (the strips' bands: a few MB of the heap; not while one's being cut: never a wait for it here)
      if (pthread_mutex_trylock(&strip_cut_mx) == 0) {
        pthread_mutex_lock(&strip_mx);
        for (int k = 0; k < 2; k++) strip_free(&strips[k]);
        pthread_mutex_unlock(&strip_mx);
        pthread_mutex_unlock(&strip_cut_mx);
      }
      break;
    case A_FAVS: fav_drop_textures(); pool_release(&pool_favs); break;
    case A_SETTINGS: if (wheel_tex) { free_later(wheel_tex); wheel_tex = NULL; } break;
  }
}
static unsigned area_frame[A_N]; // (the frame each part was last on screen)
#ifdef LV_TESTKIT
static int test_lowmem;      // (the test kit's memory test: memory said to be short everywhere)
static unsigned tk_released; // (parts that gave their memory back, counted for its report)
#endif
static SceUID main_thread;
// Every part not on screen gives its memory back. Off screen 3 frames or more, its textures go at once
// (the GPU's done with them); else as usual, three frames on.
static int release_hidden(const char *why, int at_once) {
  int a = area_of(screen), n = 0;
  int linked = a == A_WEBVIEW ? (wv_back == S_VIDEOS ? A_VIDEOS : A_WEB) : (a == A_VIEWER || a == A_SETTINGS) ? A_LIB : -1;
  for (int k = A_LIB; k < A_N; k++) {
    if (k == a || k == linked || !area_held[k]) continue;
    free_backdate = at_once && frame_no - area_frame[k] >= 3 ? 3 : 0;
    area_release(k);
    free_backdate = 0;
    area_held[k] = 0;
    n++;
    LOG("released %s (%s)\n", A_NAME[k], why);
  }
  // (and the video frames kept for the next video, ~30 MB of video memory, when no video has them)
  { int fu = 0, fc = 0; if (mem_free(&fu, &fc) == 0 && (size_t)fc < RESERVE_CDRAM + (32u << 20) && lv_video_pool_trim()) { n++; LOG("released the video frames (%s)\n", why); } }
  if (n && at_once) free_due();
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
  web_shed();
  lv_video_pool_trim();
  free_due();
  LOG("lean: the screen shown let go of what it kept ahead\n");
#ifdef LV_TESTKIT
  tk_released++;
#endif
}
static void janitor(void) {
  int a = area_of(screen);
  area_held[a] = 1; area_frame[a] = frame_no;
  if (frame_no % 10) return; // (six times a second)
  drive_reap();
  if (!mem_short(24u << 20)) return;
  release_hidden("memory short", 1);
  // (still short with the rest let go: the screen shown keeps only what it draws, and lean for a while)
  if (mem_short(24u << 20)) { int was = lean(); lean_until = frame_no + 600; if (!was) shed_here(); }
}
