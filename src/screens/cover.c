// The cover: a plain clock over everything (SELECT).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the cover: a plain clock, nothing of the vault (SELECT, from anywhere) -----
static void draw_cover_screen(void) {
  vita2d_draw_rectangle(0, 0, W, H, RGBA(10, 12, 16, 255));
  time_t t = time(NULL);
  struct tm l;
  lv_local_tm(t, &l);
  char b[16];
  strftime(b, sizeof b, "%H:%M", &l);
  text_center(W / 2, H / 2 + 20, RGBA(220, 225, 235, 255), 72, b);
  strftime(b, sizeof b, "%A", &l);
  text_center(W / 2, H / 2 + 64, RGBA(120, 128, 140, 255), 20, b);
}

// The Vita going to sleep and waking: afterwards the network's connections and the video player's
// open file may be dead, so the videos close and the connections start afresh.
static volatile int woke, going_away;
static pthread_mutex_t settings_mx = PTHREAD_MUTEX_INITIALIZER;
// (the settings and the slideshow's plan written now if they're waiting: the app may be frozen, or
//  closed from the LiveArea, any moment after the PS button)
static void prog_flush(int now); // (manga_ui.c: where each comic was left)
