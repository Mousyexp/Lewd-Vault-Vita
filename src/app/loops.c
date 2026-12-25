// The Library's videos moving on their cards, all of those on the screen at once.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// The Vita decodes one video at a time, so they aren't played: five seconds of each, up to thirty small pictures a
// second, are taken once, as fast as they decode, and kept on the card as one sheet (LOOPS; encrypted for an
// Untraceable vault) the way the GPU reads it, compressed to half a byte a pixel (media/blocks.h): 2 MB. From then on a
// video on a card is one texture and which part of it is drawn. A thread of its own reads the sheets and makes them,
// one at a time; it makes one only while the page is still and nothing plays, and drops it the moment a video's
// opened. The drawing thread keeps the list, and the textures.
enum { LOOP_N = 150, LOOP_MS = 5000, LOOP_MOST = 14, LOOP_SIDE = 2048, LOOP_BYTES = LOOP_SIDE / 8 * LOOP_SIDE * 4, LOOP_MIX = 8 }; // (pictures in one; how long; sheets held; a sheet's side and bytes; pictures its end runs into its start over)
static const LvKeep LOOPS = {DATA "/loops5", 8, 256ll << 20};
typedef struct { uintptr_t key; vita2d_texture *t; int cw, ch, cols, n, ms; unsigned used, at; } Loop; // (key: whose, item_key; ms: how long; at: when it was there)
static Loop loops[LOOP_MOST];
// (what's known of an item: 1 none kept yet, 2 it couldn't be made: tried again, later each time)
static struct { uintptr_t key; int what, tries; unsigned again; } loop_known[256];
static int loop_nknown, loop_vgen = -1;
enum { LJ_NONE, LJ_ASKED, LJ_THERE, LJ_NOT_KEPT, LJ_CANT, LJ_LATER, LJ_STOPPED };
typedef struct { char is[4]; int32_t cw, ch, cols, n, ms, rest[2]; } LoopHead; // (in front of the sheet in its file)
static struct {
  volatile int state;     // (LJ_...: ASKED it's the thread's, everything else the drawing thread's)
  volatile int stop;
  int make, vgen, cw, ch, cols, n, ms;
  uintptr_t key;
  char path[800], clip[800], file[200];
  const char *why;        // (why it couldn't)
  uint64_t kept;
  uint8_t pass[32]; int has_pass;
  uint8_t *sheet;         // (what it came back with)
} lj;
static vita2d_texture *loop_in; // (one on its way into its texture, and how far)
static size_t loop_in_at;
static pthread_mutex_t lj_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t lj_cv = PTHREAD_COND_INITIALIZER;
static int lj_on;

// A picture's size on the sheet: as big as LOOP_N of its shape fit, in whole blocks
static void loop_cell(const LvItem *it, int *w, int *h, int *cols) {
  const float a = pic_aspect(it);
  for (int c = 4; ; c++) {
    const int cw = LOOP_SIDE / c & ~3, ch = (int)((float)cw / a + 2) & ~3;
    if (ch < 8 || cw < 8 || c * (LOOP_SIDE / ch) >= LOOP_N) { *w = cw; *h = ch < 8 ? 8 : ch; *cols = c; return; }
  }
}
static void loop_block(uint8_t *sheet, int k, const uint8_t *rgba) { // (one picture into the sheet)
  const int x0 = k % lj.cols * lj.cw / 4, y0 = k / lj.cols * lj.ch / 4;
  const size_t row = (size_t)lj.cw * 4;
  for (int y = 0; y < lj.ch / 4; y++)
    for (int x = 0; x < lj.cw / 4; x++)
      lv_block_put(sheet + lv_block_at((unsigned)(x0 + x), (unsigned)(y0 + y), LOOP_SIDE / 4, LOOP_SIDE / 4) * 8, rgba + (size_t)y * 4 * row + (size_t)x * 16, row);
}
// Five seconds from a tenth of the way in (all of a short one), into the sheet: how many pictures came. From the key
// frame there on, wherever that is: decoded up to the very place, one with few key frames took longer than it was given
static int loop_take(LvVideo *v, uint8_t *sheet, uint8_t *one) {
  const uint64_t dur = lv_video_duration(v);
  if (dur > 20000) lv_video_seek(v, (int64_t)(dur / 10));
  int n = 0;
  int64_t first = 0, last = 0;
  const uint64_t began = sceKernelGetProcessTimeWide();
  uint64_t came = began;
  while (n < LOOP_N && !lj.stop) {
    int64_t at = 0;
    const int r = lv_video_next(v, 100, &at);
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (r < 0) break;
    if (!r) { if (now - came > 10000000) break; continue; }
    came = now;
    if (n && at <= last) continue;
    if (n && at - last < 28) continue; // (sixty a second: every other one)
    if (n && (at - first >= LOOP_MS || (n > 30 && now - began > 45000000))) break;
    if (!n) first = at;
    last = at;
    lv_video_copy(v, one, (size_t)lj.cw * 4, lj.cw, lj.ch);
    loop_block(sheet, n++, one);
  }
  lj.n = n;
  lj.ms = n > 1 ? (int)((last - first) * n / (n - 1)) : 0; // (its last one lasts as long as the others)
  if (lj.ms > 60000) lj.ms = 60000;
  return n;
}
static LvVideo *loop_open(const char *path) { return path[0] ? lv_video_open_pictures(path, lj.has_pass ? lj.pass : NULL) : NULL; }
static int loop_make(void) {
  LvVideo *v = lj.clip[0] && on_card(lj.clip) ? loop_open(lj.clip) : NULL;
  if (v && !lj.stop && lv_video_duration(v) < LOOP_MS * 9 / 10 && lj.path[0]) { // (the PC's own clip, if it's long enough)
    LvVideo *own = NULL;
    lv_video_close(v); v = NULL; // (there's one decoder)
    own = loop_open(lj.path);
    v = own || lj.stop ? own : loop_open(lj.clip);
  }
  if (!v && !lj.stop) v = loop_open(lj.path);
  if (!v) { lj.why = "didn't open"; return lj.stop ? LJ_STOPPED : LJ_CANT; }
  uint8_t *s = heap_room(LOOP_BYTES + (4u << 20)) ? calloc(1, sizeof(LoopHead) + LOOP_BYTES) : NULL, *one = s ? malloc((size_t)lj.cw * (size_t)lj.ch * 4) : NULL;
  const int n = one ? loop_take(v, s + sizeof(LoopHead), one) : 0, none = one == NULL;
  free(one);
  lv_video_close(v);
  if (lj.stop || none) { free(s); lj.why = "not enough memory"; return lj.stop ? LJ_STOPPED : LJ_LATER; }
  if (n < 2) { free(s); lj.why = n ? "only one picture came" : "no picture came"; return LJ_CANT; }
  const LoopHead head = {"LVL", lj.cw, lj.ch, lj.cols, lj.n, lj.ms, {0, 0}};
  memcpy(s, &head, sizeof head);
  lj.sheet = s;
  const uint8_t *key = lj.has_pass ? lj.pass : NULL;
  if (!cache_broken && lv_write_all(lj.file, key, s, sizeof head + LOOP_BYTES) != 0) { lv_keep_folder(&LOOPS, lj.kept); lv_write_all(lj.file, key, s, sizeof head + LOOP_BYTES); }
  return LJ_THERE;
}
static int loop_read(void) {
  size_t n = 0;
  if (!heap_room(LOOP_BYTES + (4u << 20))) return LJ_LATER;
  uint8_t *b = lv_read_all(lj.file, lj.has_pass ? lj.pass : NULL, &n);
  LoopHead h;
  if (b && n == sizeof h + LOOP_BYTES) {
    memcpy(&h, b, sizeof h);
    if (!memcmp(h.is, "LVL", 4) && h.cw == lj.cw && h.ch == lj.ch && h.cols == lj.cols && h.n >= 2 && h.n <= LOOP_N && h.ms > 0 && h.ms <= 60000) {
      lj.n = h.n; lj.ms = h.ms; lj.sheet = b;
      return LJ_THERE;
    }
  }
  free(b);
  return LJ_NOT_KEPT;
}
static void *loop_main(void *arg) {
  (void)arg;
  pin_to_core(1); // (off the drawing thread's core)
  for (;;) {
    pthread_mutex_lock(&lj_mx);
    while (lj.state != LJ_ASKED) pthread_cond_wait(&lj_cv, &lj_mx);
    pthread_mutex_unlock(&lj_mx);
    const int r = lj.make ? loop_make() : loop_read();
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
static void loops_free(void) { if (loop_in) { release_tex(loop_in); loop_in = NULL; } for (int k = 0; k < LOOP_MOST; k++) loop_drop(&loops[k]); }
static int loop_what(uintptr_t key) { for (int k = 0; k < 256; k++) if (loop_known[k].key == key) return loop_known[k].what == 2 && loop_known[k].again && (int)(frame_no - loop_known[k].again) >= 0 ? 1 : loop_known[k].what; return 0; }
// (2: not to be had now. After ten seconds it's tried again, after forty, and so on, six times: what was wrong may
//  have been the moment, not the video. It used to be left out until the app was started again)
static void loop_note(uintptr_t key, int what) {
  int k = 0;
  while (k < 256 && loop_known[k].key != key) k++;
  if (k == 256) { k = loop_nknown; loop_nknown = (loop_nknown + 1) & 255; loop_known[k].key = key; loop_known[k].tries = 0; }
  loop_known[k].what = what;
  if (what != 2) return;
  const int t = loop_known[k].tries++;
  loop_known[k].again = t < 6 ? (frame_no + (600u << (2 * t))) | 1 : 0;
}
static void loop_later(uintptr_t key) { // (nothing wrong with it: no room just now)
  loop_note(key, 2);
  for (int k = 0; k < 256; k++) if (loop_known[k].key == key) { loop_known[k].tries--; loop_known[k].again = (frame_no + 300) | 1; }
}
static const char *loop_why; // (the last one that couldn't be made: why. Settings says)
static int loops_not(void) { int n = 0; for (int k = 0; k < 256; k++) n += loop_known[k].key && loop_known[k].what == 2 && loop_known[k].tries; return n; }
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
  snprintf(end, sizeof end, "-%dx%d.lvl", lj.cw, lj.ch);
  lj.kept = lv_keep_name(vault.root, it->path, it->id);
  lv_keep_path(&LOOPS, lj.kept, end, lj.file, sizeof lj.file);
  const uint8_t *k = lv_key(&vault);
  if ((lj.has_pass = k != NULL)) memcpy(lj.pass, k, 32);
  pthread_mutex_lock(&lj_mx);
  lj.state = LJ_ASKED;
  pthread_cond_signal(&lj_cv);
  pthread_mutex_unlock(&lj_mx);
}
// (room for one more, in main memory or video memory, and both still well clear of what makes the app let go of things)
static vita2d_texture *loop_tex(int only_ask) {
  static vita2d_texture yes;
  int user = 0, cdram = 0;
  if (mem_free(&user, &cdram) != 0) user = cdram = 1 << 30;
  const int far = 28 << 20, in_user = user - LOOP_BYTES > (int)RESERVE_USER + far, in_cdram = cdram - LOOP_BYTES > (int)RESERVE_CDRAM + far;
  if (only_ask) return in_user || in_cdram ? &yes : NULL;
  vita2d_texture *t = in_user && (user > cdram || !in_cdram) ? tex_blocks(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, LOOP_SIDE) : NULL;
  if (!t && in_cdram) t = tex_blocks(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, LOOP_SIDE);
  return t;
}
// (what the thread came back with: into a texture, some of it a frame)
static void loop_came(void) {
  pthread_mutex_lock(&lj_mx); // (held for a moment only: what the thread wrote is seen whole)
  const int r = lj.state;
  pthread_mutex_unlock(&lj_mx);
  if (r == LJ_NONE || r == LJ_ASKED) return;
  const int mine = lj.vgen == vgen;
  if (r == LJ_THERE && mine) {
    if (!loop_in) {
      loop_in_at = 0;
      Loop *l = &loops[0];
      for (int k = 0; k < LOOP_MOST; k++) { if (!loops[k].t) { l = &loops[k]; break; } if (loops[k].used < l->used) l = &loops[k]; }
      loop_drop(l);
      loop_in = loop_tex(0);
    }
    if (loop_in) {
      const uint64_t t0 = sceKernelGetProcessTimeWide();
      uint8_t *to = vita2d_texture_get_datap(loop_in);
      scr_stamp(loop_in);
      while (loop_in_at < LOOP_BYTES) {
        memcpy(to + loop_in_at, lj.sheet + sizeof(LoopHead) + loop_in_at, 64 << 10);
        loop_in_at += 64 << 10;
        if (loop_in_at < LOOP_BYTES && sceKernelGetProcessTimeWide() - t0 > 1200) return;
      }
      for (int k = 0; k < LOOP_MOST; k++) if (!loops[k].t) { loops[k] = (Loop){lj.key, loop_in, lj.cw, lj.ch, lj.cols, lj.n, lj.ms, drawn_no, now_at()}; loop_in = NULL; break; }
      if (loop_in) { free_later(loop_in); loop_in = NULL; }
      loop_note(lj.key, 0);
    } else loop_later(lj.key); // (it's on the card by now)
  } else if (loop_in) { free_later(loop_in); loop_in = NULL; }
  if (mine && r == LJ_NOT_KEPT) loop_note(lj.key, 1);
  else if (mine && r == LJ_CANT) { loop_why = lj.why; loop_note(lj.key, 2); LOG("loops: %s %s\n", lj.path, lj.why); }
  else if (mine && r == LJ_LATER) loop_later(lj.key);
  free(lj.sheet); lj.sheet = NULL;
  lj.state = LJ_NONE;
}
// Every frame of the Library: the videos seen (items, the chosen one first). still: nothing moves the page and nothing plays
static int loops_wait; // (some of those are still to be made: the chosen one's own preview waits its turn, lib_preview_tick)
static void loops_tick(const int *seen, int n, int still) {
  if (loop_vgen != vgen) { loop_vgen = vgen; loops_free(); memset(loop_known, 0, sizeof loop_known); loop_why = NULL; }
  loop_came();
  loops_wait = 0;
  static int quiet, room = 1;
  quiet = still ? quiet + 1 : 0;
  if (eco_on || cfg.oneprev || lean()) n = 0;
  if (n && every(20)) {
    room = loop_tex(1) != NULL && heap_room(12u << 20);
    // (none: those out of sight go first)
    for (int k = 0; !room && k < LOOP_MOST; k++) if (loops[k].t && drawn_no - loops[k].used > 30) { loop_drop(&loops[k]); break; }
  }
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
static void loop_pic(const Loop *l, int k, float x, float y, float w, float h, float lift, int on, float a) {
  cover_src_w = l->cw - 2; cover_src_h = l->ch - 2; cover_at_x = k % l->cols * l->cw + 1; cover_at_y = k / l->cols * l->ch + 1;
  draw_cover_lift(l->t, x, y, w, h, lift, on, RGBA(255, 255, 255, (int)(255 * a)));
  cover_src_w = cover_src_h = cover_at_x = cover_at_y = 0;
}
static void loop_draw(int i, float x, float y, float w, float h, float lift, int on) {
  if (eco_on || cfg.oneprev) return;
  Loop *l = loop_of(item_key(i));
  if (!l) return;
  l->used = drawn_no;
  // (each picture up for as many screens as it lasts in the video: a whole number of them where that's all but so.
  //  Its last few run into its first, so it goes round without a jolt)
  double each = l->ms * 0.05994 / l->n;
  if (fabs(each - round(each)) < 0.02 * each) each = round(each);
  if (each < 1) each = 1;
  const int mix = l->n >= 4 * LOOP_MIX ? LOOP_MIX : 0, round_ = l->n - mix;
  const int k = (int)fmod(floor((double)(frame_no - l->at) / each), round_);
  const float a = cv_soft(run(l->at, 18));
  live();
  loop_pic(l, k + mix, x, y, w, h, lift, on, a);
  if (mix && k >= round_ - mix) loop_pic(l, k - (round_ - mix), x, y, w, h, lift, on, a * (float)(k - (round_ - mix) + 1) / (mix + 1));
}
// (Settings' words on it: and how many couldn't be made, and why)
static const char *loops_say(void) {
  static char b[160];
  const int no = loops_not();
  if (!no || !loop_why || cfg.oneprev || cfg.eco) return "In the Library: every video on the screen moves on its card, or only the chosen one";
  snprintf(b, sizeof b, "%d video%s can't move on %s card%s yet (the last one %s); tried again later", no, no > 1 ? "s" : "", no > 1 ? "their" : "its", no > 1 ? "s" : "", loop_why);
  return b;
}
