// The Library's videos moving on their cards, all of those on the screen at once.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// The Vita decodes one video at a time, so they aren't played: two seconds of each, sixteen small pictures, are
// taken once, as fast as they decode, and kept on the card as one sheet (LOOPS, as the cards' pictures are:
// encrypted for an Untraceable vault). From then on a video on a card is one texture and which part of it is drawn.
// A thread of its own reads the sheets and makes them, one at a time; it makes one only while the page is still and
// nothing plays, and drops it the moment a video's opened. The drawing thread keeps the list, and the textures.
enum { LOOP_N = 16, LOOP_MOST = 14, LOOP_AREA = 15000, LOOP_BEAT = 7 }; // (pictures in one; sheets held; a picture's pixels; frames each is up)
static const LvKeep LOOPS = {DATA "/loops", 32, 96ll << 20};
typedef struct { uintptr_t key; vita2d_texture *t; int cw, ch, cols; unsigned used, at; } Loop; // (key: whose, item_key; at: when it was there)
static Loop loops[LOOP_MOST];
// (what's known of an item: 1 none kept yet, 2 none to be had)
static struct { uintptr_t key; int what; } loop_known[256];
static int loop_nknown, loop_vgen = -1;
enum { LJ_NONE, LJ_ASKED, LJ_THERE, LJ_NOT_KEPT, LJ_CANT, LJ_STOPPED };
static struct {
  volatile int state;     // (LJ_...: ASKED it's the thread's, everything else the drawing thread's)
  volatile int stop;
  int make, vgen, cw, ch, cols;
  uintptr_t key;
  char path[800], clip[800], file[200];
  uint64_t kept;
  uint8_t pass[32]; int has_pass;
  LvPixels px;
} lj;
static Stage loop_in;     // (one on its way into its texture)
static pthread_mutex_t lj_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t lj_cv = PTHREAD_COND_INITIALIZER;
static int lj_on;
static int mem_short(size_t need); // (app/memory.c)

static void loop_cell(const LvItem *it, int *w, int *h, int *cols) { // (in eights: a JPEG's blocks, so no picture runs into the next)
  const float a = pic_aspect(it);
  *h = ((int)(sqrtf(LOOP_AREA / a) + 4)) & ~7; *w = ((int)(*h * a + 4)) & ~7;
  *cols = 1000 / *w < LOOP_N ? 1000 / *w : LOOP_N;
}
// Two seconds from a tenth of the way in (all of a short one), into the sheet: how many pictures came
static int loop_take(LvVideo *v, uint8_t *sheet, size_t stride) {
  const uint64_t dur = lv_video_duration(v);
  const int64_t from = dur > 20000 ? (int64_t)(dur / 10) : 0, each = dur > 0 && dur < 2400 ? (int64_t)(dur / LOOP_N) : 125;
  if (from) lv_video_seek(v, from);
  int n = 0;
  const uint64_t by = sceKernelGetProcessTimeWide() + 8000000;
  while (n < LOOP_N && !lj.stop && sceKernelGetProcessTimeWide() < by) {
    int64_t at = 0;
    const int r = lv_video_next(v, 100, &at);
    if (r < 0) break;
    if (!r || at < from + n * each - 20) continue;
    lv_video_copy(v, sheet + stride * (size_t)(n / lj.cols * lj.ch) + (size_t)(n % lj.cols * lj.cw) * 4, stride, lj.cw, lj.ch);
    n++;
  }
  return n;
}
static int loop_make(void) {
  LvVideo *v = lj.clip[0] && on_card(lj.clip) ? lv_video_open_pictures(lj.clip, lj.has_pass ? lj.pass : NULL) : NULL;
  if (!v && !lj.stop && lj.path[0]) v = lv_video_open_pictures(lj.path, lj.has_pass ? lj.pass : NULL);
  if (!v) return lj.stop ? LJ_STOPPED : LJ_CANT;
  const int w = lj.cw * lj.cols, h = lj.ch * ((LOOP_N + lj.cols - 1) / lj.cols);
  uint8_t *s = heap_room((size_t)w * (size_t)h * 8) ? calloc((size_t)w * (size_t)h, 4) : NULL;
  const int n = s ? loop_take(v, s, (size_t)w * 4) : 0;
  lv_video_close(v);
  if (lj.stop || !s) { free(s); return LJ_STOPPED; }
  if (n < 2) { free(s); return LJ_CANT; }
  for (int k = n; k < LOOP_N; k++) // (fewer: round again)
    for (int y = 0; y < lj.ch; y++)
      memcpy(s + ((size_t)(k / lj.cols * lj.ch + y) * (size_t)w + (size_t)(k % lj.cols * lj.cw)) * 4, s + ((size_t)(k % n / lj.cols * lj.ch + y) * (size_t)w + (size_t)(k % n % lj.cols * lj.cw)) * 4, (size_t)lj.cw * 4);
  lj.px = (LvPixels){s, w, h};
  size_t en = 0;
  uint8_t *enc = cache_broken ? NULL : lv_encode_card(&lj.px, &en);
  if (enc && lv_write_all(lj.file, lj.has_pass ? lj.pass : NULL, enc, en) != 0) { lv_keep_folder(&LOOPS, lj.kept); lv_write_all(lj.file, lj.has_pass ? lj.pass : NULL, enc, en); }
  free(enc);
  return LJ_THERE;
}
static void *loop_main(void *arg) {
  (void)arg;
  pin_to_core(1); // (off the drawing thread's core)
  for (;;) {
    pthread_mutex_lock(&lj_mx);
    while (lj.state != LJ_ASKED) pthread_cond_wait(&lj_cv, &lj_mx);
    pthread_mutex_unlock(&lj_mx);
    int r = LJ_NOT_KEPT;
    size_t n = 0;
    uint8_t *b = lj.make ? NULL : lv_read_all(lj.file, lj.has_pass ? lj.pass : NULL, &n);
    if (b) {
      const int w = lj.cw * lj.cols, h = lj.ch * ((LOOP_N + lj.cols - 1) / lj.cols);
      if (lv_decode(b, n, w, h, &lj.px) == 0) {
        if (lj.px.w == w && lj.px.h == h) r = LJ_THERE;
        else { free(lj.px.rgba); lj.px.rgba = NULL; }
      }
      free(b);
    } else if (lj.make) r = loop_make();
    memset(lj.pass, 0, sizeof lj.pass);
    pthread_mutex_lock(&lj_mx);
    lj.state = r;
    pthread_mutex_unlock(&lj_mx);
  }
  return NULL;
}
// (a video's about to be opened: there's one decoder. It stops within a picture or two, and whoever opens waits for it)
static void loops_yield(void) { if (lj.state == LJ_ASKED && lj.make) lj.stop = 1; }
static void loop_drop(Loop *l) { if (l->t) free_later(l->t); memset(l, 0, sizeof *l); }
static void loops_free(void) { stage_drop(&loop_in); for (int k = 0; k < LOOP_MOST; k++) loop_drop(&loops[k]); }
static int loop_what(uintptr_t key) { for (int k = 0; k < 256; k++) if (loop_known[k].key == key) return loop_known[k].what; return 0; }
static void loop_note(uintptr_t key, int what) {
  for (int k = 0; k < 256; k++) if (loop_known[k].key == key) { loop_known[k].what = what; return; }
  loop_known[loop_nknown].key = key; loop_known[loop_nknown].what = what;
  loop_nknown = (loop_nknown + 1) & 255;
}
static Loop *loop_of(uintptr_t key) { for (int k = 0; k < LOOP_MOST; k++) if (loops[k].t && loops[k].key == key) return &loops[k]; return NULL; }
static void loop_ask(int i, int make) {
  const LvItem *it = &vault.items[i];
  if (!lj_on) {
    pthread_t t; pthread_attr_t at;
    pthread_attr_init(&at); pthread_attr_setstacksize(&at, 512 * 1024); // (it opens videos: FFmpeg wants room)
    lj_on = pthread_create(&t, &at, loop_main, NULL) == 0;
    pthread_attr_destroy(&at);
    if (!lj_on) return;
    pthread_detach(t);
  }
  lj.key = item_key(i); lj.vgen = vgen; lj.make = make; lj.stop = 0;
  loop_cell(it, &lj.cw, &lj.ch, &lj.cols);
  snprintf(lj.path, sizeof lj.path, "%s", it->path ? it->path : "");
  if (!lv_clip_name(&vault, it, lj.clip, sizeof lj.clip)) lj.clip[0] = 0;
  char end[32];
  snprintf(end, sizeof end, "-%dx%d.jpg", lj.cw, lj.ch);
  lj.kept = lv_keep_name(vault.root, it->path, it->id);
  lv_keep_path(&LOOPS, lj.kept, end, lj.file, sizeof lj.file);
  const uint8_t *k = lv_key(&vault);
  if ((lj.has_pass = k != NULL)) memcpy(lj.pass, k, 32);
  pthread_mutex_lock(&lj_mx);
  lj.state = LJ_ASKED;
  pthread_cond_signal(&lj_cv);
  pthread_mutex_unlock(&lj_mx);
}
// (what the thread came back with: into a texture, some rows a frame)
static void loop_came(void) {
  pthread_mutex_lock(&lj_mx); // (held for a moment only: what the thread wrote is seen whole)
  const int r = lj.state;
  pthread_mutex_unlock(&lj_mx);
  if (r == LJ_NONE || r == LJ_ASKED) return;
  const int mine = lj.vgen == vgen;
  if (r == LJ_THERE && !loop_in.t && mine && lj.px.rgba) {
    if (!stage_put(&loop_in, tex_raw((unsigned)lj.px.w, (unsigned)lj.px.h), &lj.px)) { free(lj.px.rgba); lj.px.rgba = NULL; loop_note(lj.key, 2); lj.state = LJ_NONE; return; }
  }
  if (loop_in.t) {
    vita2d_texture *t = stage_step(&loop_in, sceKernelGetProcessTimeWide(), 1500);
    if (!t) return;
    if (!mine) free_later(t);
    else {
      Loop *l = &loops[0];
      for (int k = 0; k < LOOP_MOST; k++) { if (!loops[k].t) { l = &loops[k]; break; } if (loops[k].used < l->used) l = &loops[k]; }
      loop_drop(l);
      *l = (Loop){lj.key, t, lj.cw, lj.ch, lj.cols, drawn_no, now_at()};
      loop_note(lj.key, 0);
    }
  } else if (mine && (r == LJ_NOT_KEPT || r == LJ_CANT)) loop_note(lj.key, r == LJ_CANT ? 2 : 1);
  free(lj.px.rgba); lj.px.rgba = NULL;
  lj.state = LJ_NONE;
}
// Every frame of the Library: the videos seen (items, the chosen one first). still: nothing moves the page and nothing plays
static int loops_wait; // (some of those are still to be made: the chosen one's own preview waits its turn, lib_preview_tick)
static void loops_tick(const int *seen, int n, int still) {
  if (loop_vgen != vgen) { loop_vgen = vgen; loops_free(); memset(loop_known, 0, sizeof loop_known); }
  loop_came();
  loops_wait = 0;
  static int quiet, room = 1;
  quiet = still ? quiet + 1 : 0;
  if (eco_on || cfg.oneprev || lean()) n = 0;
  if (n && every(20)) room = !mem_short(32u << 20);
  if (!n || !room) return;
  int make = -1, ask = -1;
  for (int k = 0; k < n && k < LOOP_MOST && ask < 0; k++) {
    const uintptr_t key = item_key(seen[k]);
    if (loop_of(key)) continue;
    const int what = loop_what(key);
    if (!what) ask = seen[k]; else if (what == 1 && make < 0) make = seen[k];
  }
  const int busy = lj.state != LJ_NONE;
  loops_wait = make >= 0 || (busy && lj.make);
  if (busy) return;
  if (make >= 0 && quiet > 20 && lib_preview_on()) { lib_preview_drop(); return; } // (the chosen one's own preview: once more, when the others are made)
  if (ask >= 0) loop_ask(ask, 0);
  else if (make >= 0 && quiet > 20 && !lv_video_any()) loop_ask(make, 1);
}
// Over its card as it's drawn, if there is one
static void loop_draw(int i, float x, float y, float w, float h, float lift, int on) {
  if (eco_on || cfg.oneprev) return;
  Loop *l = loop_of(item_key(i));
  if (!l) return;
  l->used = drawn_no;
  const int k = (int)((frame_no / LOOP_BEAT + (unsigned)(l - loops) * 5) % LOOP_N); // (not all of them starting over at once)
  cover_src_w = l->cw - 2; cover_src_h = l->ch - 2; cover_at_x = k % l->cols * l->cw + 1; cover_at_y = k / l->cols * l->ch + 1;
  draw_cover_lift(l->t, x, y, w, h, lift, on, RGBA(255, 255, 255, (int)(255 * cv_soft(run(l->at, 18)))));
  cover_src_w = cover_src_h = cover_at_x = cover_at_y = 0;
}
