// Opening and closing the full view: the hero card flying in and out.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// Everything of the picture shown is in lmove and lfly (app/flight.c): its swipe, its zoom, its way out of its card.
static uintptr_t row_key; // (opened from a card of the row over the grid: whose. It goes back there, as long as it's that one)
static void vmove_reset(void) { page_rest(&lmove); }
// The card of the one at k in the Library's grid, in sight (the page goes there, if it isn't)
static void lib_bring(int k) {
  if (k < 0 || k >= nshown) return;
  sel = k;
  if (k >= lgrid.n) return;
  const Rect r = lgrid.r[k];
  if (r.y < scroll || r.y + r.h > scroll + H - TOP - BAR) scroll = fmaxf(0, floorf(r.y - 40));
  scroll_v = 0;
}
// Which card the one shown goes home to: the row's it was opened from, or its own in the grid, in sight
static uintptr_t view_home(void) {
  rows_again(); // (library.c)
  const uintptr_t key = item_key(shown[vk]);
  if (row_key == key) return key + 1; // (keys are places in memory: this one's nobody else's)
  row_key = 0;
  lib_bring(vk);
  return key;
}
static void slide_begin(void); // (slide_bar.c)
static void passed_forget(void); // (next_up.c)
static void open_viewer(int k, int show) {
  LOG("open_viewer %d show=%d\n", k, show);
  if (k >= 0 && k < nshown && is_locked(shown[k]) && !show) {
    sfx_nope();
    char m[80];
    snprintf(m, sizeof m, "Locked until the slideshow reaches level %d", vault.items[shown[k]].nsfw);
    say(m);
    return;
  }
  slideshow = show; passed_forget();
  const int from_page = screen == S_LIBRARY;
  vmove_reset();
  details = 0;
  details_sp = (Spring){0, 0};
  chrome_until = frame_no + 360;
  screen = S_VIEWER;
  PT("open_viewer start");
  show_item(k);
  if (show) slide_begin();
  PT("show_item");
  fly_end(&lfly);
  view_chrome = (Spring){0, 0};
  if (!nshown || (row_key && row_key != item_key(shown[vk]))) row_key = 0;
  // (a comic's page too, out of its own card or its book's cover; not while the first one's guide is still to come)
  if (from_page && !show && nshown && (!lib_reading_comic() || (cfg.cintro && lc_comes()))) { fly_out(&lfly, item_key(shown[vk]) + (row_key != 0)); turn_own = 1; }
}
static int close_quiet; // (its sound already played: the picture flew home first)
static void close_viewer(void) {
  if (!close_quiet) sfx(SFX_BACK);
  close_quiet = 0;
  // (a slideshow running when the full view closes ends now, and says so now: not left on, to be
  //  announced as stopped whenever a picture is next opened)
  if (slideshow) { slideshow = 0; say(ss.on ? "Slideshow paused \u00b7 the session carries on" : "Slideshow ended"); }
  PT("close start");
  // (the edits made in it: written once things are still, as any (edits_at), not as it closes)
  account_time();
  stop_video();
  PT("stop_video");
  resume_save();
  PT("resume_save");
  views_save_async();
  PT("views_save_async");
  screen = S_LIBRARY;
  if (nshown && vk < nshown) view_home();
  row_key = 0;
  book_back_to_all(); // (a book opened from All: back there, at its card)
}
// (leaving it: the picture, or the video's, goes back into its card, as it came out of it. A slideshow's just closes)
static void view_leave(void) {
  if (!slideshow && nshown && vk < nshown && lfly.was.w > 1 && !lib_reading_comic()) {
    LvVideo *v = vid && lv_video_width(vid) > 0 && !lv_video_failed(vid) ? vid : NULL;
    sfx(SFX_BACK); close_quiet = 1;
    if (v) { resume_note(); vid = NULL; } // (its player goes with it, and is closed once it's there)
    fly_home(&lfly, view_home(), NULL, v);
    turn_own = 1;
  }
  close_viewer();
}
// (over the Library, once its page is drawn)
static vita2d_texture *big_of(int item) {
  if (big_item == item && big_tex) return big_tex;
  for (int c = 0; c < 2; c++) if (bigc_item[c] == item && bigc_tex[c]) return bigc_tex[c];
  return thumb_of(item);
}
static void lib_fly_draw(void) {
  if (lfly.phase != FLY_HOME) return;
  int i = -1;
  for (int k = 0; k < nshown && i < 0; k++) { const int j = (sel + k) % nshown; if (item_key(shown[j]) == (lfly.id & ~(uintptr_t)1)) i = shown[j]; }
  vita2d_texture *t = i >= 0 ? big_of(i) : NULL;
  scr_stamp(t);
  fly_home_draw(&lfly, t, t ? vita2d_texture_get_width(t) : 0, t ? vita2d_texture_get_height(t) : 0);
}
// The Library drawn behind the picture: as it is, but nothing on it answers
static void library_behind(void) {
  const Input keep = in;
  const int s = screen;
  memset(&in, 0, sizeof in);
  screen = S_LIBRARY;
  page_behind = 1;
  draw_library();
  page_behind = 0;
  screen = s;
  in = keep;
}

static void fmt_time(uint64_t ms, char *o, size_t n) { int s = (int)(ms / 1000); snprintf(o, n, "%d:%02d", s / 60, s % 60); }

static int tall_fit; static float tall_my;
static int lv_por; static float lv_mx, lv_my, lv_aw = W, lv_ah = H; // (how the full view shows this one: viewopt.c)
