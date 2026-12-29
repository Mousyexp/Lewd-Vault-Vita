// Videos that move on their cards, all of those in sight at once.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// The Vita decodes one video at a time, so they aren't played: twelve seconds of each, some thirty pictures a
// second, are taken once, as fast as they decode, and shown one and a half times as fast, round and round (the Browser's:
// seven and a half, they have to be fetched). They go back to a picture that looks like the one after the last: no two of
// them are ever laid over each other, it goes on as if it were the same shot.
// They're made as small as the card shows them (media/small.h), compressed the way the GPU reads them, half a byte a
// pixel (media/blocks.h), and kept on the memory card (media/reel.h; encrypted for an Untraceable vault). From then on a
// video that moves is a picture or two drawn, no more.
// In memory they lie in leaves, textures of 1024 by 1024, so many pictures to each. A video in sight has as many leaves as
// there are for it: mostly all of it, else as far as they go, round and round over that.
// Two threads do the work. One reads what's kept. The other makes what isn't, while the page is still and nothing plays, and
// drops it the moment a video's opened: first the first second of each video in sight, then each of them whole. The drawing
// thread keeps the lists and shares out the leaves; a thread writes into those it was given, and says how far it is.
// A page's kind says whose cards they are: 0 the Library's, 1 the Browser's, whose videos are fetched first
// (screens/web_loops.c): their first moments from memory as soon as the first KB are here, the next cards' too, so that
// those move the moment they're scrolled to.
enum {
  LOOP_MS = 12000, LOOP_GUESS = 360,   // (so much of a video, and how many pictures that mostly is)
  LOOP_WEB_MS = 7500, LOOP_WEB_GUESS = 225,
  LOOP_FIRST = 12, LOOP_LEAST = 8,     // (its first moment: under half a second; with fewer than that it doesn't move yet)
  LOOP_SEEN = 64, LOOP_NEXT = 12, LOOPS_MOST = 96,
  SLAB_N = 8, SLABS = 14, LEAVES = SLABS * SLAB_N, SLAB_BYTES = SLAB_N * LV_LEAF_BYTES,
  LEAF_SOON = -1, LEAF_NONE = -2,
};
#define LOOP_STEP 25.025 // (ms of a video to each beat of the screen: 1000 / 59.94, one and a half times)

// ---------- the leaves: eight in one piece of memory, fourteen such pieces at most ----------
typedef struct { vita2d_texture *all, leaf[SLAB_N]; uint8_t *mem; int vram; unsigned idle; } Slab; // (idle: since when none of them is anyone's)
static Slab slabs[SLABS];
static struct { short whose; unsigned since; } leaves[LEAVES]; // (1 + the loop's place; 0 nobody's, since then)
static int slabs_more;                                         // (how many more pieces there's memory for)

enum { LOOP_NEW, LOOP_NOT, LOOP_KEPT, LOOP_ALL, LOOP_BAD }; // (not looked for yet; none kept; kept; made, but it couldn't be written; not to be had now)
typedef struct {
  int id;                     // (never the same twice; 0: nobody's place)
  int kind; uintptr_t key;    // (the page's kind, and whose it is there. 0: not known just now, but by its name)
  uint64_t name;
  short cw, ch, cols, per;    // (a picture's size, how many to a row of a leaf, and to a leaf)
  short leaf[LV_REEL_PARTS];  // (-1: none)
  int what, n, ms, whole;     // (n: how many pictures there are of it, 0 not known)
  int guess, have, share;     // (how many there may be; so many in its leaves, from the first on; leaves it may have)
  int full; unsigned full_at; // (with so many parts to have, there was no leaf for its next one, then)
  int vw, vh;                 // (the video's own size, once it's been opened for this; 0: not known)
  int odd;                    // (it isn't its card's shape, and wasn't made: 1 its own size is vw, vh, 2 only its shape is; 3 the site's few seconds of it aren't)
  int heavy, job, dead;       // (it takes long; 1 + the thread that's at it; to be let go of once it isn't)
  unsigned again;             // (LOOP_BAD: tried again then, 0 never)
  unsigned seen, drawn, came; // (when it was last asked for, last drawn, and first shown)
  int there;                  // (one is kept on the card: LJ_THERE)
  int first;                  // (its first moment's been looked for: moments_read)
  uint16_t at[LV_REEL_MOST + 1];
  uint8_t look[LV_REEL_MOST][LV_REEL_LOOK];
  // (which moment of it is up; the moment this round ends and the one it goes on at then, with so many pictures there)
  double t, v; unsigned t_at; int end, to, seam, k;
  int goes, jumps, tight;     // (how it moves: loop_step. It'd be seen to jump where it goes round; that was looked for near its end only)
  float a, swing;
} Loop;
static Loop loops[LOOPS_MOST];
static int loop_ids;
static struct { uint64_t name; int tries; unsigned again; } loop_bad[64]; // (those that couldn't be made)
static int loop_nbad;
static uint64_t loop_done[64]; static int loop_ndone; // (those made ahead, or tried)
static uint64_t strip_done[256]; static int strip_ndone; // (those whose frames over the bar are kept, or were tried: strips.c)
static uint64_t loop_mark(uint64_t name, int cw, int ch) { return name ^ ((uint64_t)cw << 40 | (uint64_t)ch << 20 | 1); }

typedef struct { uintptr_t key; int at; } LoopSeen; // (a card: whose, and which of its page's)
static struct { unsigned frame, list; int kind, n, next, still; float rowh; LoopSeen c[LOOP_SEEN + LOOP_NEXT]; } loop_now; // (list: which list of items or posts that is)
static volatile int wgen; // (web.c: which list of posts is there)
static const LvKeep *loop_keep(int kind) { return kind ? &WLOOPS : &LOOPS; }
static unsigned loop_list(int kind) { return kind ? (unsigned)wgen : vault.listed; }

enum { LJ_READ, LJ_FIRST, LJ_MAKE, LJ_AHEAD, LJ_THERE, LJ_MOMENTS, LJ_STRIP }; // (what a thread's asked: parts of a kept one; the first second; all of it, to be kept; that, and only onto the card; which of some are kept; the first moments of some: moments_read)
enum { LJ_NONE, LJ_ASKED, LJ_OVER };                           // (its state: only while it's ASKED is it the thread's)
enum { LR_OK, LR_NOT, LR_CANT, LR_LATER, LR_STOPPED };         // (what came of it)
typedef struct {
  volatile int state, stop;
  int what, loop, kind, heavy;
  int get; LvGrow *grow; int cut;                              // (the Browser's: which fetch it comes by, or -1; what's here of it; it broke off early)
  int cw, ch, cols, per, from, parts;                          // (READ: from this part up to that one)
  uint8_t *volatile to[LV_REEL_PARTS];                         // (where each part goes)
  volatile int none;                                           // (no more places than those)
  volatile int have;                                           // (so many are there, from the first on)
  uint16_t at[LV_REEL_MOST + 1];
  uint8_t look[LV_REEL_MOST][LV_REEL_LOOK];
  int r, n, ms, whole, kept, gif;                              // (gif: its path is a GIF's)
  int vw, vh;                                                  // (the video's own size, or 0)
  int of_clip;                                                 // (it's made from the PC's preview clip of it)
  int loose, odd;                                              // (its card's shape is only a guess; Loop's)
  const char *why;
  char path[800], clip[800], file[200];
  uint64_t name;
  struct { int loop, id, is; char file[120]; } ask[24]; int nask; // (THERE: those, and whether they are)
  struct { int loop, id, cw, ch; uint8_t *to; uint64_t name; volatile int have, over; uint16_t at[LOOP_FIRST]; uint8_t look[LOOP_FIRST][LV_REEL_LOOK]; } mo[24]; int nmo, nmo_to; // (MOMENTS: those, the first nmo_to into their leaves, the rest only into memory)
  uint8_t pass[32]; int has_pass;
  Threads th;
  pthread_cond_t cv;
} LoopJob;
static LoopJob lj[2] = {{.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}}; // (who reads, who makes)
static pthread_mutex_t lj_mx = PTHREAD_MUTEX_INITIALIZER;
typedef struct { float shape, secs; int w, h; } LoopOf; // (its card's shape, how long it is, and how big: 0 where that isn't known)

// ---------- the Browser's (screens/web_loops.c) ----------
static LoopOf web_loop_of(int at);
static int web_loop_loose(int at);                                      // (its card's shape is only guessed)
static uint64_t web_loop_name(int at);
static LvVideo *web_loop_open(LoopJob *j);                              // (the maker's thread)
static void web_loop_took(LoopJob *j);                                  // (the same: it has all it wants of it)
static int web_loop_spoilt(LoopJob *j);                                 // (the same: nothing came of it. 1: it's had another way, then)
static void web_loops_run(Loop **in, const int *at, int n, int all, int quiet, int go); // (what's fetched, and handed to the maker; from n on: the next cards')
static void web_gets_stop(void);
static int head_judge(int kind, const char *html, char *url, size_t cap, int *size); // (media/heads.h: what a video's page says, and its threads)
static void *head_main(void *arg);

// ---------- the threads ----------
// The first moment of each of the Library's lies on its shelf too (core/shelf.h), all in it: they come in a read or two for a
// page, not a file opened for each and a megabyte read of it, and those of the next cards are in memory before they're
// scrolled to. So what's on a page moves with its stills, and the rest of each is read while that plays
typedef struct { uint16_t n, cw, ch, no; uint16_t at[LOOP_FIRST]; uint8_t look[LOOP_FIRST][LV_REEL_LOOK]; } Moment; // (then its pictures, as in a reel's part)
static void moment_put(uint64_t name, const LvReel *r, const uint8_t *part, size_t len) { // (len: as far as its LOOP_FIRSTth ends)
  Moment m = {LOOP_FIRST, (uint16_t)r->cw, (uint16_t)r->ch, 0, {0}, {{0}}};
  uint8_t *b = len < (900u << 10) ? malloc(sizeof m + len) : NULL;
  LvShelf *s = b ? shelf_take() : NULL;
  if (s) {
    memcpy(m.at, r->at, sizeof m.at); memcpy(m.look, r->look, sizeof m.look);
    memcpy(b, &m, sizeof m); memcpy(b + sizeof m, part, len);
    lv_shelf_put(s, (LvShelfKey){name, KIND_MOVES(r->cw, r->ch)}, b, sizeof m + len);
  }
  shelf_give(s);
  free(b);
}
// (one just made: its first moment read from its file, for the next time)
static void moment_of(const LoopJob *j) {
  LvReelIn in;
  if (lv_reel_open(&in, j->file, j->has_pass ? j->pass : NULL) != 0) return;
  size_t n = 0;
  const int per = lv_reel_per(in.r.cw, in.r.ch), most = in.r.n < per ? in.r.n : per;
  uint8_t *b = most >= LOOP_FIRST ? lv_reel_part(&in, 0, &n) : NULL, *px = b ? malloc((size_t)in.r.cw * in.r.ch / 2) : NULL;
  const uint8_t *at = b;
  int k = 0;
  while (px && k < LOOP_FIRST && lv_reel_next(&at, b + n, k == 0, px, in.r.cw, in.r.ch)) k++;
  if (k == LOOP_FIRST) moment_put(j->name, &in.r, b, (size_t)(at - b));
  free(px); free(b);
  lv_reel_close(&in);
}
static void moment_new(const LoopJob *j, const LvReel *r, const uint8_t *part, size_t len) { // (one kept before there was a shelf, or let go of there)
  LvShelf *s = shelf_take();
  const int is = !s || lv_shelf_has(s, (LvShelfKey){j->name, KIND_MOVES(r->cw, r->ch)});
  shelf_give(s);
  if (!is) moment_put(j->name, r, part, len);
}
static int moments_read(LoopJob *j) {
  LvShelfKey k[24];
  LvShelf *s = shelf_take();
  if (!s) return LR_OK;
  for (int i = 0; i < j->nmo; i++) k[i] = (LvShelfKey){j->mo[i].name, KIND_MOVES(j->mo[i].cw, j->mo[i].ch)};
  lv_shelf_bring(s, k, j->nmo_to, &j->stop); // (those in sight, and on the screen; then the ones after them)
  for (int i = 0; i < j->nmo_to && !j->stop; i++) {
    const int cw = j->mo[i].cw, ch = j->mo[i].ch, cols = lv_reel_cols(cw);
    size_t n; void *hold;
    const uint8_t *b = lv_shelf_get(s, k[i], &n, &hold), *at = b + sizeof(Moment);
    Moment m;
    uint8_t *px = b && n > sizeof m ? malloc((size_t)cw * ch / 2) : NULL;
    if (px) memcpy(&m, b, sizeof m);
    if (px && m.n == LOOP_FIRST && m.cw == cw && m.ch == ch && lv_reel_per(cw, ch) >= LOOP_FIRST) {
      int q = 0;
      memcpy(j->mo[i].at, m.at, sizeof m.at); memcpy(j->mo[i].look, m.look, sizeof m.look);
      for (; q < LOOP_FIRST && !j->stop && lv_reel_next(&at, b + n, q == 0, px, cw, ch); q++) lv_blocks_into(j->mo[i].to, LV_LEAF, q % cols * cw, q / cols * ch, px, cw, ch);
      flag_set(j->mo[i].have, q);
    }
    free(px);
    lv_shelf_done(s, hold);
    flag_set(j->mo[i].over, 1);
  }
  if (!j->stop) lv_shelf_bring(s, k + j->nmo_to, j->nmo - j->nmo_to, &j->stop);
  shelf_give(s);
  return j->stop ? LR_STOPPED : LR_OK;
}
static int loop_read(LoopJob *j) {
  LvReelIn in;
  if (!j->file[0] || lv_reel_open(&in, j->file, j->has_pass ? j->pass : NULL) != 0) return LR_NOT;
  int r = in.r.cw == j->cw && in.r.ch == j->ch ? LR_OK : LR_NOT;
  if (j->kind == 1 && j->cw * 11 < j->ch * 10 && in.r.vw <= 0) r = LR_NOT; // (an upright one made from its site's few seconds, which lie down: a piece of it only. Made again, from the video)
  uint8_t *blocks = r == LR_OK ? malloc((size_t)j->cw * (size_t)j->ch / 2) : NULL;
  if (r == LR_OK && !blocks) r = LR_LATER;
  if (r == LR_OK) { j->n = in.r.n; j->ms = in.r.ms; j->whole = in.r.whole; j->vw = in.r.vw; j->vh = in.r.vh; memcpy(j->at, in.r.at, sizeof j->at); memcpy(j->look, in.r.look, sizeof j->look); }
  for (int p = j->from; r == LR_OK && p < in.parts && p < j->parts && j->to[p] && !j->stop; p++) {
    const int m = j->n - p * j->per < j->per ? j->n - p * j->per : j->per;
    size_t n = 0;
    uint8_t *b = lv_reel_part(&in, p, &n);
    const uint8_t *at = b;
    if (!b) r = LR_LATER;
    for (int k = 0; b && k < m && !j->stop; k++) {
      if (!lv_reel_next(&at, b + n, k == 0, blocks, j->cw, j->ch)) { r = LR_NOT; break; } // (not as it was written)
      lv_blocks_into(j->to[p], LV_LEAF, k % j->cols * j->cw, k / j->cols * j->ch, blocks, j->cw, j->ch);
      flag_set(j->have, p * j->per + k + 1);
      if (!p && k + 1 == LOOP_FIRST && j->kind == 0) moment_new(j, &in.r, b, (size_t)(at - b));
    }
    free(b);
  }
  free(blocks);
  lv_reel_close(&in);
  return j->stop ? LR_STOPPED : r;
}
// (which of those are on the card at all: with a page of new ones, looked for one by one, frame after frame, the last began
//  a good while after the first)
static int loop_there(LoopJob *j) {
  SceIoStat st;
  for (int k = 0; k < j->nask && !j->stop; k++) j->ask[k].is = sceIoGetstat(j->ask[k].file, &st) >= 0;
  return j->stop ? LR_STOPPED : LR_OK;
}
// (a picture's light, in four by four fields)
static void loop_look(const uint8_t *y, int cw, int ch, uint8_t *look) {
  for (int f = 0; f < LV_REEL_LOOK; f++) {
    const int x0 = f % 4 * cw / 4, x1 = (f % 4 + 1) * cw / 4, y0 = f / 4 * ch / 4, y1 = (f / 4 + 1) * ch / 4;
    unsigned sum = 0, n = 0;
    for (int b = y0; b < y1; b += 3) for (int a = x0; a < x1; a += 3) { sum += y[b * cw + a]; n++; }
    look[f] = (uint8_t)(n ? sum / n : 0);
  }
}
// One more picture of it, the n-th from `first` on, made blocks: onto the card, and where it goes in memory while there is a place
static void loop_place(LoopJob *j, const uint8_t *blocks, int n, int ms, int *into) {
  const int p = n / j->per, q = n % j->per;
  uint8_t *to = *into ? j->to[p] : NULL;
  for (int w = 0; *into && !to && !flag_get(j->none) && !j->stop && w < 15; w++) { sceKernelDelayThread(4000); to = j->to[p]; }
  if (*into && !to) to = j->to[p]; // (given just before that was said)
  j->at[n] = (uint16_t)ms;
  if (to) { lv_blocks_into(to, LV_LEAF, q % j->cols * j->cw, q / j->cols * j->ch, blocks, j->cw, j->ch); flag_set(j->have, n + 1); }
  else *into = 0;
}
static void loop_put(LoopJob *j, LvLook *look, const LvSmall *s, LvReelOut *o, int hd, int full, int n, int ms, int *into) {
  lv_look_next(look, s->y, s->u, s->v, hd, full, !(n % j->per)); // (a part begins with a whole one)
  if (o) lv_reel_add(o, lv_look_blocks(look), lv_look_changed(look));
  loop_look(s->y, j->cw, j->ch, j->look[n]);
  loop_place(j, lv_look_blocks(look), n, ms, into);
}
// (as much of it as was asked for. A first moment has as many as it moves with, however few there are to a second)
static int loop_enough(int most, int n, int ms, int all) { return n >= most || (most < LV_REEL_MOST ? n >= LOOP_LEAST && ms >= most * 1000 / 30 : ms >= all); }
// (the Library's: whether the video has the shape its card is made by, what the list of the vault says or a guess where that
//  says nothing. If it hasn't, the card's made its shape first: the preview would show a piece of it only, as if zoomed in)
static int loop_off(LoopJob *j, int w, int h) {
  if (w <= 0 || h <= 0) return 0;
  j->vw = w; j->vh = h;
  const float off = clamp_aspect((float)w / (float)h) * (float)j->ch / (float)j->cw;
  return off < 0.93f || off > 1.07f ? j->odd = 1 : 0;
}
// From a tenth of the way in (all of a short one). From the key frame there on, wherever that is: decoded up to the very
// place, one with few key frames took longer than all the rest. One whose site only sends it from its start on: from there
static int loop_take(LoopJob *j, LvVideo *v, int most, int secs, LvReelOut *o) {
  const uint64_t dur = lv_video_duration(v), began = sceKernelGetProcessTimeWide();
  const size_t one = (size_t)j->cw * (size_t)j->ch;
  const LvGrow *g = j->grow;
  int from = dur > (g ? 90000 : 20000) && !(g && g->whole) ? (int)(dur / 10) : 0; // (one that's fetched: a short one from its start, that's here already)
  const int turn = lv_video_turned(v); // (a phone's, held upright: lies in its file, and is stood up here)
  uint8_t *yuv = malloc(one * (turn ? 6 : 3));
  LvLook *look = lv_look_new(j->cw, j->ch);
  const LvSmall small = {yuv, yuv + one, yuv + 2 * one, j->cw, j->ch}, lies = {yuv + 3 * one, yuv + 4 * one, yuv + 5 * one, j->ch, j->cw};
  int n = 0, r = yuv && look ? LR_OK : LR_LATER, into = 1, ended = 0;
  int64_t first = 0, last = 0, end = 0;
  uint64_t came = began;
  if (j->get >= 0) { // (an upright one whose card lies down, or the other way: its card is made its shape first, or it's cut to a piece of itself)
    const int own = j->vw > 0 && j->vh > 0, w = own ? j->vw : turn ? lv_video_height(v) : lv_video_width(v), h = own ? j->vh : turn ? lv_video_width(v) : lv_video_height(v);
    const float off = w > 0 && h > 0 ? clamp_aspect((float)w / (float)h) * (float)j->ch / (float)j->cw : 1;
    if (off < 0.93f ? own || j->loose : off > 1.07f && own) { j->odd = own ? 1 : 2; j->vw = w; j->vh = h; free(yuv); lv_look_free(look); return LR_STOPPED; }
  }
  else if (!j->of_clip && loop_off(j, turn ? lv_video_height(v) : lv_video_width(v), turn ? lv_video_width(v) : lv_video_height(v))) { free(yuv); lv_look_free(look); return j->loop < 0 ? LR_CANT : LR_STOPPED; }
  if (from) lv_video_seek(v, from);
  while (r == LR_OK && !j->stop) {
    int64_t at = 0;
    const int got = lv_video_next(v, 30, &at);
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (from && !n && (got < 0 || now - came > 6000000)) { from = 0; came = now; lv_video_seek(v, 0); continue; } // (nothing comes from there: from its start)
    if (got < 0) { ended = 1; break; }
    if (!got) {
      if (from && !n && g && g->whole) { from = 0; lv_video_seek(v, 0); }
      if (now - came > 10000000) break;
      continue;
    }
    came = now;
    if (!n) first = at;
    else if (at - last < 28) continue; // (sixty a second: every other one)
    if (n && (loop_enough(most, n, (int)(at - first), j->get >= 0 ? LOOP_WEB_MS : LOOP_MS) || now - began > (uint64_t)secs * 1000000)) { end = at; break; }
    int hd = 0, full = 0;
    if (lv_video_small(v, turn ? &lies : &small, &hd, &full) != 0) { r = LR_LATER; break; }
    if (turn) lv_small_turn(&lies, &small, turn);
    loop_put(j, look, &small, o, hd, full, n++, (int)(at - first), &into);
    last = at;
  }
  if (ended && n > 1) end = last + (last - first) / (n - 1); // (its last one lasts as long as the others)
  if (!end) end = last + 33;
  free(yuv);
  lv_look_free(look);
  if (j->stop) return LR_STOPPED;
  if (r != LR_OK) { j->why = "not enough memory"; return r; }
  if (n < 2) { j->why = n ? "only one picture came" : "no picture came"; return LR_CANT; }
  j->n = n;
  j->ms = (int)(end - first < last - first + 2000 ? end - first : last - first + 2000);
  j->whole = ended && !from && first < 100 && (!g || g->done || (g->total > 0 && g->have >= g->total)); // (all of it, from its start: many a clip is made to go round)
  j->at[n] = (uint16_t)j->ms;
  return LR_OK;
}
// A GIF without a clip (or a WebP that moves): its own file, from its start, each picture for as long as it says (gifplay.c)
static int loop_take_gif(LoopJob *j, int most, LvReelOut *o) {
  const size_t one = (size_t)j->cw * (size_t)j->ch;
  size_t size = 0;
  int w = 0, h = 0, n = 0, into = 1, over = 0, last = -100, at = 0, r = LR_LATER;
  uint8_t *b = gif_bytes(j->path, j->has_pass ? j->pass : NULL, &size, &j->stop, 0), *px = NULL, *yuv = NULL;
  void *work = NULL;
  LvLook *look = NULL;
  Anim g = {0};
  if (j->stop) { free(b); return LR_STOPPED; }
  if (!b || !anim_size(b, size, &w, &h) || w > 4096 || h > 4096) { free(b); j->why = "not a GIF that can be read"; return LR_CANT; }
  if (loop_off(j, w, h)) { free(b); return j->loop < 0 ? LR_CANT : LR_STOPPED; }
  if (heap_room(anim_needs(w, h) + (size_t)w * h * 4 + (8u << 20)) && (px = malloc((size_t)w * h * 4 + 16)) && (yuv = malloc(one * 3)) && (work = calloc(1, LV_SMALL_ROOM(w))) && (look = lv_look_new(j->cw, j->ch)) && anim_open(&g, b, size)) r = LR_OK;
  const LvSmall small = {yuv, yuv + one, yuv + 2 * one, j->cw, j->ch};
  while (r == LR_OK && !j->stop) {
    if (anim_next(&g) != 1) { over = 1; break; }
    if (at - last >= 28) { // (more than some thirty a second: not all of them)
      if (n && loop_enough(most, n, at, LOOP_MS)) break;
      int each;
      const uint8_t *of = anim_px(&g, &each);
      if (each == 3) { memcpy(px, of, (size_t)w * h * 3); gif_widen(px, (size_t)w * h); of = px; }
      lv_small(&(LvWhole){.y = of, .yp = w * 4, .w = w, .h = h}, &small, work);
      loop_put(j, look, &small, o, 0, 1, n++, at, &into);
      last = at;
    }
    at += g.ms;
  }
  anim_close(&g);
  lv_look_free(look); free(work); free(yuv); free(px); free(b);
  if (j->stop) return LR_STOPPED;
  if (r != LR_OK) { j->why = "not enough memory"; return r; }
  if (n < 2) { j->why = n ? "only one picture came" : "no picture came"; return LR_CANT; }
  j->n = n; j->ms = at < last + 2000 ? at : last + 2000; j->whole = over; j->at[n] = (uint16_t)j->ms;
  return LR_OK;
}
static LvVideo *loop_open(LoopJob *j, const char *path) { return path[0] && !j->stop ? lv_video_open_pictures(path, j->has_pass ? j->pass : NULL, NULL, &j->stop) : NULL; }
static LvVideo *loop_open_item(LoopJob *j) {
  // (the PC's own clip of it, if it's long enough, and as sharp as it's wanted)
  LvVideo *v = j->clip[0] && on_card(j->clip) ? loop_open(j, j->clip) : NULL;
  j->of_clip = v != NULL;
  if (v && j->path[0] && (lv_video_duration(v) < LOOP_MS * 9 / 10 || lv_video_width(v) < j->cw || lv_video_height(v) < j->ch)) {
    lv_video_close(v); // (there's one decoder)
    v = loop_open(j, j->path);
    j->of_clip = !v;
    if (!v) v = loop_open(j, j->clip);
  }
  return v ? v : loop_open(j, j->path);
}
static int loop_strip(LoopJob *j) { // (the frames over its bar)
  const int r = strip_make(j->path, j->name, j->has_pass ? j->pass : NULL, &j->stop);
  return r < 0 ? LR_STOPPED : r ? LR_OK : LR_CANT;
}
static int loop_make(LoopJob *j) {
  const uint8_t *key = j->has_pass ? j->pass : NULL;
  if (j->what == LJ_AHEAD) {
    LvReelIn in;
    if (lv_reel_open(&in, j->file, key) == 0) {
      lv_reel_close(&in);
      LvShelf *s = j->kind == 0 ? shelf_take() : NULL;
      const int is = !s || lv_shelf_has(s, (LvShelfKey){j->name, KIND_MOVES(j->cw, j->ch)});
      shelf_give(s);
      if (!is) moment_of(j);
      return LR_OK;
    }
  }
  LvVideo *v = j->get >= 0 ? web_loop_open(j) : j->gif ? j->clip[0] && on_card(j->clip) ? loop_open(j, j->clip) : NULL : loop_open_item(j);
  if (!v && (!j->gif || !j->path[0])) { if (!j->why[0]) j->why = "didn't open"; return j->stop || (j->get >= 0 && web_loop_spoilt(j)) ? LR_STOPPED : LR_CANT; }
  LvReelOut *o = NULL;
  if (j->what != LJ_FIRST && j->file[0] && !cache_broken && !(o = lv_reel_new(j->file, key, j->cw, j->ch))) { lv_keep_folder(loop_keep(j->kind), j->name); o = lv_reel_new(j->file, key, j->cw, j->ch); }
  const uint64_t began = sceKernelGetProcessTimeWide();
  const int most = j->what == LJ_FIRST ? LOOP_FIRST : LV_REEL_MOST;
  int r = v ? loop_take(j, v, most, j->what == LJ_FIRST ? 4 : j->get >= 0 ? 30 : j->heavy ? 90 : 30, o) : loop_take_gif(j, most, o);
  j->heavy = sceKernelGetProcessTimeWide() - began > (j->what == LJ_FIRST ? 3000000u : 15000000u);
  if (j->get >= 0) { if (r == LR_CANT && web_loop_spoilt(j)) r = LR_STOPPED; web_loop_took(j); }
  if (v) lv_video_close(v);
  if (o) {
    static LvReel is; // (the maker's alone)
    is = (LvReel){.cw = j->cw, .ch = j->ch, .n = j->n, .ms = j->ms, .whole = j->whole, .vw = j->vw, .vh = j->vh};
    memcpy(is.at, j->at, sizeof is.at); memcpy(is.look, j->look, sizeof is.look);
    j->kept = lv_reel_end(o, r == LR_OK && !j->cut ? &is : NULL) == 0 && !j->cut;
    if (j->kept && r == LR_OK && j->kind == 0) moment_of(j);
  }
  return r;
}
static void *loop_main(void *arg) {
  LoopJob *j = arg;
  pin_to_core(1); // (off the drawing thread's core)
  for (;;) {
    pthread_mutex_lock(&lj_mx);
    while (j->state != LJ_ASKED) pthread_cond_wait(&j->cv, &lj_mx);
    pthread_mutex_unlock(&lj_mx);
    j->r = j->what == LJ_READ ? loop_read(j) : j->what == LJ_THERE ? loop_there(j) : j->what == LJ_MOMENTS ? moments_read(j) : j->what == LJ_STRIP ? loop_strip(j) : loop_make(j);
    if (j->what == LJ_AHEAD && j->kind == 0 && !j->gif && j->r == LR_OK && !j->stop) loop_strip(j); // (a new one's: with its preview)
    memset(j->pass, 0, sizeof j->pass);
    flag_set(j->state, LJ_OVER);
  }
  return NULL;
}
// (a video's about to be opened: there's one decoder, and one Wi-Fi. It stops within a picture or two, and whoever opens waits for it)
static void loops_yield(void) { if (flag_get(lj[1].state) == LJ_ASKED) lj[1].stop = 1; web_gets_stop(); }

// ---------- the leaves shared out ----------
static vita2d_texture *leaf_tex(int k) { return &slabs[k / SLAB_N].leaf[k % SLAB_N]; }
static uint8_t *leaf_mem(int k) { return slabs[k / SLAB_N].mem + (size_t)(k % SLAB_N) * LV_LEAF_BYTES; }
static int loop_parts(const Loop *l) { return ((l->n ? l->n : l->guess) + l->per - 1) / l->per; }
// (all but its first `parts` given back)
static void loop_cut(Loop *l, int parts) {
  if (!parts && l->what == LOOP_ALL) { l->what = LOOP_NOT; l->n = 0; } // (nowhere now: made again)
  for (int p = parts; p < LV_REEL_PARTS; p++) if (l->leaf[p] >= 0) { leaves[l->leaf[p]].whose = 0; leaves[l->leaf[p]].since = drawn_no; l->leaf[p] = -1; }
  if (l->have > parts * l->per) l->have = parts * l->per;
}
static void loop_drop(Loop *l) {
  if (!l->id) return;
  if (l->job) { l->dead = 1; lj[l->job - 1].stop = 1; return; } // (its thread still writes there)
  loop_cut(l, 0);
  memset(l, 0, sizeof *l);
}
static int slab_held(int s) { int n = 0; for (int k = 0; k < SLAB_N; k++) n += leaves[s * SLAB_N + k].whose != 0; return n; }
static void slab_free(int s) { free_later(slabs[s].all); memset(&slabs[s], 0, sizeof slabs[s]); }
// (how many more pieces fit in main memory and in video memory, both still well clear of what makes the app let go of things)
static int slab_room(int *user, int *vram) {
  int u = 0, v = 0;
  if (mem_free(&u, &v) != 0) return *user = *vram = 0;
  *user = (u - (int)RESERVE_USER - (28 << 20)) / SLAB_BYTES; *vram = (v - (int)RESERVE_CDRAM - (28 << 20)) / SLAB_BYTES;
  if (*user < 0) *user = 0;
  if (*vram < 0) *vram = 0;
  return *user + *vram;
}
// (a helper takes it: four megabytes, and the GPU told of them, was a screen missed)
static struct { volatile int st; int may[2], vram; vita2d_texture *all, leaf[SLAB_N]; } slab_got; // (st: 0 not asked for, 1 on its way, 2 there. may: which memory it may be in, the better one first)
static void *slab_main(void *arg) {
  (void)arg;
  slab_got.all = NULL;
  for (int go = 0; go < 2 && !slab_got.all; go++) {
    if (slab_got.may[go] < 0) continue;
    slab_got.all = tex_blocks(slab_got.may[go] ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW : SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, LV_LEAF, SLAB_N, slab_got.leaf);
    slab_got.vram = slab_got.may[go];
  }
  flag_set(slab_got.st, 2);
  return NULL;
}
static int slab_comes(void) { return flag_get(slab_got.st) == 1; }
static int slab_new(void) { // (one a frame at most: where it is, -1 none, or it's on its way: slab_comes)
  static unsigned last;
  int s = 0, user = 0, vram = 0;
  while (s < SLABS && slabs[s].all) s++;
  if (s == SLABS || last == drawn_no || slab_comes()) return -1;
  if (flag_get(slab_got.st) != 2) {
    if (!slab_room(&user, &vram)) return -1;
    const int first = user < vram;
    slab_got.may[0] = (first ? vram : user) ? first : -1; slab_got.may[1] = (first ? user : vram) ? !first : -1;
    slab_got.st = 1;
    if (aside(slab_main, NULL, 32)) return -1;
    slab_main(NULL); // (nobody there for it: here)
  }
  last = drawn_no;
  slab_got.st = 0;
  slabs[s].all = slab_got.all; slabs[s].vram = slab_got.vram;
  memcpy(slabs[s].leaf, slab_got.leaf, sizeof slabs[s].leaf);
  if (!slabs[s].all) { slabs_more = 0; return -1; }
  slabs[s].mem = vita2d_texture_get_datap(&slabs[s].leaf[0]);
  slabs[s].idle = drawn_no;
  for (int k = 0; k < SLAB_N; k++) { leaves[s * SLAB_N + k].whose = 0; leaves[s * SLAB_N + k].since = drawn_no - 3; }
  return s;
}
// One for part p of l: which, or LEAF_SOON (one's being given back: the GPU may still be drawing from it), or LEAF_NONE.
// A free one, else a new piece, else from one out of sight (the longest so, its first part last), else from one that has
// more than its share
static int leaf_for(Loop *l, int p) {
  if (l->leaf[p] >= 0) return l->leaf[p];
  int soon = 0, at = -1;
  for (int k = 0; k < LEAVES && at < 0; k++) {
    if (!slabs[k / SLAB_N].all) { k += SLAB_N - 1; continue; }
    if (leaves[k].whose) continue;
    if (drawn_no - leaves[k].since >= 3) at = k; else soon = 1;
  }
  if (at < 0 && soon) return LEAF_SOON;
  if (at < 0) { const int s = slab_new(); if (s >= 0) at = s * SLAB_N; else if (slab_comes()) return LEAF_SOON; }
  if (at >= 0) { leaves[at].whose = (short)(l - loops + 1); return l->leaf[p] = (short)at; }
  for (int least = 1; least >= 0; least--) {
    Loop *o = NULL;
    for (int k = 0; k < LOOPS_MOST; k++) { Loop *c = &loops[k]; if (c->id && !c->job && c->seen != drawn_no && c->leaf[least] >= 0 && (!o || (int)(c->seen - o->seen) < 0)) o = c; }
    if (o) { loop_cut(o, least); return LEAF_SOON; }
  }
  Loop *o = NULL;
  int more = 0;
  for (int k = 0; k < LOOPS_MOST; k++) {
    Loop *c = &loops[k];
    int has = 0;
    if (!c->id || c->job || c == l) continue;
    while (has < LV_REEL_PARTS && c->leaf[has] >= 0) has++;
    if (has - c->share > more) { more = has - c->share; o = c; }
  }
  if (o) { loop_cut(o, o->share + more - 1); return LEAF_SOON; }
  return LEAF_NONE;
}
// (six times a second or so: memory got short elsewhere, a piece of that kind goes back, the one with the least in sight; and
//  one nobody has had anything in for four seconds)
// (two stay for the next page's previews, as long as memory's plentiful: four megabytes taken anew was a screen missed)
static int slab_spare(int s) {
  int n = 0;
  for (int k = 0; k < SLABS; k++) n += k != s && slabs[k].all && !slab_held(k);
  return n < 2;
}
static void slabs_look(void) {
  int u = 0, v = 0, user = 0, vram = 0, any = 0;
  for (int s = 0; s < SLABS; s++) {
    if (!slabs[s].all) continue;
    any = 1;
    if (slab_held(s)) slabs[s].idle = drawn_no; else if (drawn_no - slabs[s].idle > 240 && !slab_spare(s)) slab_free(s);
  }
  static unsigned came; // (one that came, and nobody took: given back too)
  if (flag_get(slab_got.st) != 2) came = drawn_no; else if (drawn_no - came > 240) { free_later(slab_got.all); slab_got.st = 0; }
  slabs_more = slab_room(&user, &vram);
  if (!any || mem_free(&u, &v) != 0) return;
  for (int in_vram = 0; in_vram < 2; in_vram++) {
    if (in_vram ? v >= (int)RESERVE_CDRAM + (26 << 20) : u >= (int)RESERVE_USER + (26 << 20)) continue;
    int best = -1, least = 99;
    for (int s = 0; s < SLABS; s++) {
      int seen = 0, busy = 0;
      if (!slabs[s].all || slabs[s].vram != in_vram) continue;
      for (int k = 0; k < SLAB_N; k++) { const int w = leaves[s * SLAB_N + k].whose; if (w) { seen += loops[w - 1].seen == drawn_no; busy |= loops[w - 1].job; } }
      if (!busy && seen < least) { least = seen; best = s; }
    }
    if (best < 0) continue;
    for (int k = 0; k < SLAB_N; k++) {
      const int w = leaves[best * SLAB_N + k].whose;
      if (w) for (int p = 0; p < LV_REEL_PARTS; p++) if (loops[w - 1].leaf[p] == best * SLAB_N + k) { loop_cut(&loops[w - 1], p); break; }
    }
    slab_free(best);
  }
}
// (under the loading screen, one a frame: the two that stay. Taken as the Library's first cards came in, each was a screen missed)
static int slabs_ready(void) { // (1: they're there, or not wanted, or there's no room)
  int n = 0;
  if (eco_on || cfg.oneprev) return 1;
  for (int s = 0; s < SLABS; s++) n += slabs[s].all != NULL;
  return n >= 2 || (slab_new() < 0 && !slab_comes());
}
// (all of a page's let go of, or everybody's: -1. What a thread's writing into goes when that's over)
static void loops_let(int kind, int spare) {
  for (int k = 0; k < LOOPS_MOST; k++) if (loops[k].id && (kind < 0 || loops[k].kind == kind)) loop_drop(&loops[k]);
  for (int s = 0; s < SLABS; s++) if (slabs[s].all && !slab_held(s) && (!spare || !slab_spare(s))) slab_free(s);
  if (!spare && flag_get(slab_got.st) == 2) { free_later(slab_got.all); slab_got.st = 0; } // (one that came, and nobody has yet)
}
static void loops_free(int kind) { loops_let(kind, 0); }

// (an item's key may be another's by now: its loop is found by its name again)
static void loops_vault(void) {
  static int was = -1;
  if (was == vgen) return;
  was = vgen;
  for (int k = 0; k < LOOPS_MOST; k++) if (loops[k].kind == 0) loops[k].key = 0;
}

// ---------- what each one is ----------
static LoopOf loop_of(int kind, int at) {
  if (kind) return web_loop_of(at);
  const LvItem *it = &vault.items[at];
  return (LoopOf){pic_aspect(it), (float)it->duration, it->width, it->height};
}
static uint64_t loop_name(int kind, int at) { if (kind) return web_loop_name(at); const LvItem *it = &vault.items[at]; return lv_keep_name(vault.root, it->path, it->id); }
// A picture's size: about as high as the row its card is in, and no more than the video has; of those the one that leaves
// the least of a leaf empty
static void loop_cell(const LoopOf *o, float rowh, int *w, int *h) {
  const float a = o->shape, most = o->w > 0 && o->h > 0 ? fminf((float)o->h, (float)o->w / a) : 4096;
  float best = 0;
  *w = *h = 0;
  for (int ch = (int)(rowh * 0.78f + 3) & ~3; ch <= (int)(rowh * 1.02f); ch += 4) {
    const int cw = (int)((float)ch * a + 2) & ~3;
    if (*h && (cw > LV_SMALL_MOST || (float)ch > most + 2)) break;
    const float good = (float)(LV_LEAF / cw * (LV_LEAF / ch) * cw * ch) / (LV_LEAF * LV_LEAF) + 0.35f * (float)ch / rowh;
    if (good > best) { best = good; *w = cw; *h = ch; }
  }
}
// (the place of the one for that card: what's there of it already, else a new one's, NULL there's none)
static Loop *loop_want(int kind, const LoopSeen *c, float rowh) {
  const LoopOf o = loop_of(kind, c->at);
  static int from; // (they come in the same order each time: the one after the last one found, mostly)
  int cw, ch;
  loop_cell(&o, rowh, &cw, &ch);
  for (int j = 0; j < LOOPS_MOST; j++) {
    const int k = (from + j) % LOOPS_MOST;
    Loop *l = &loops[k];
    if (l->id && l->key == c->key && l->kind == kind && l->cw == cw && l->ch == ch && !l->dead) { from = k + 1; return l; }
  }
  const uint64_t name = loop_name(kind, c->at);
  Loop *to = NULL;
  for (int k = 0; k < LOOPS_MOST; k++) {
    Loop *l = &loops[k];
    if (l->id && l->name == name && l->kind == kind && l->cw == cw && l->ch == ch && !l->dead) { l->key = c->key; return l; }
    if (l->job || (to && !to->id)) continue;
    if (!l->id || (l->seen != drawn_no && (!to || (int)(l->seen - to->seen) < 0))) to = l;
  }
  if (!to) return NULL;
  loop_drop(to);
  *to = (Loop){.id = ++loop_ids, .kind = kind, .key = c->key, .name = name, .cw = (short)cw, .ch = (short)ch, .cols = (short)lv_reel_cols(cw), .per = (short)lv_reel_per(cw, ch), .seen = drawn_no - 1};
  const int most = kind ? LOOP_WEB_GUESS : LOOP_GUESS;
  to->guess = o.secs > 0 && o.secs * 30 < most ? (int)(o.secs * 30) + 1 : most;
  for (int p = 0; p < LV_REEL_PARTS; p++) to->leaf[p] = -1;
  for (int k = 0; k < 64; k++) if (loop_bad[k].tries && loop_bad[k].name == name) { to->what = LOOP_BAD; to->again = loop_bad[k].again; }
  return to;
}
// (not to be had now. After three seconds it's tried again, after six, and so on, eight times: what was wrong may have been
//  the moment, not the video)
static const char *loop_why; // (the last one that couldn't be made: why. Settings says)
static void loop_failed(Loop *l, int its_own) {
  int k = 0;
  if (!its_own) { l->what = LOOP_BAD; l->again = (frame_no + 300) | 1; return; } // (nothing wrong with it: no memory just now)
  while (k < 64 && !(loop_bad[k].tries && loop_bad[k].name == l->name)) k++;
  if (k == 64) { k = loop_nbad; loop_nbad = (loop_nbad + 1) & 63; loop_bad[k].name = l->name; loop_bad[k].tries = 0; }
  const int t = loop_bad[k].tries++;
  l->what = LOOP_BAD;
  l->again = loop_bad[k].again = t < 8 ? (frame_no + (180u << t)) | 1 : 0;
}
// (memory's short, all of them go. The one that was being made may be what took it: that's tried again later, and later still,
//  not at once: a video of 4K had them all made over and over again, and none was ever there)
static void loops_short(void) {
  LoopJob *const j = &lj[1];
  if (flag_get(j->state) == LJ_ASKED) {
    j->stop = 1;
    loop_why = "not enough memory";
    if (j->loop >= 0) loop_failed(&loops[j->loop], 1); else { loop_done[loop_ndone] = loop_mark(j->name, j->cw, j->ch); loop_ndone = (loop_ndone + 1) & 63; }
  }
  loops_free(-1);
}
static void loop_fine(uint64_t name) { for (int k = 0; k < 64; k++) if (loop_bad[k].name == name) loop_bad[k].tries = 0; }
static void loop_anew(uintptr_t key) { // (its file has come: looked at again)
  for (int k = 0; k < LOOPS_MOST; k++) if (loops[k].id && loops[k].key == key && loops[k].what == LOOP_BAD) { loops[k].what = LOOP_NEW; loops[k].again = 0; loop_fine(loops[k].name); }
}

// ---------- asked, and followed ----------
static int loop_thread(int t) { // (1: it's there)
  LoopJob *j = &lj[t];
  if (j->th.state == 2) return 1;
  j->th.what = loop_main; j->th.with = j; j->th.many = 1; j->th.kb = t ? 512 : 96; // (one opens videos: FFmpeg wants room)
  threads_begin(&j->th);
  return 0; // (it's on its way: asked again in a moment)
}
static void loop_begin(LoopJob *j) {
  pthread_mutex_lock(&lj_mx);
  j->state = LJ_ASKED;
  pthread_cond_signal(&j->cv);
  pthread_mutex_unlock(&lj_mx);
}
static int loop_ask(int t, int what, Loop *l, int at, int cw, int ch, int get) {
  LoopJob *j = &lj[t];
  if (!loop_thread(t)) return 0;
  const int kind = l ? l->kind : what == LJ_AHEAD ? 0 : loop_now.kind;
  const LvItem *it = kind ? NULL : &vault.items[at];
  const uint8_t *k = it ? lv_key(&vault) : NULL;
  char end[32];
  j->what = what; j->loop = l ? (int)(l - loops) : -1; j->kind = kind; j->heavy = l && l->heavy;
  j->grow = NULL; j->cut = 0;
  j->cw = cw; j->ch = ch; j->cols = lv_reel_cols(cw); j->per = lv_reel_per(cw, ch);
  j->name = l ? l->name : loop_name(j->kind, at);
  j->stop = j->have = j->n = j->kept = 0; j->none = !l; j->why = "";
  j->vw = l ? l->vw : 0; j->vh = l ? l->vh : 0;
  j->odd = j->of_clip = 0; j->loose = kind && l && web_loop_loose(at);
  j->from = l && what == LJ_READ ? l->have / l->per : 0; j->parts = 0;
  for (int p = 0; p < LV_REEL_PARTS; p++) { j->to[p] = l && l->leaf[p] >= 0 ? leaf_mem(l->leaf[p]) : NULL; if (j->to[p] && j->parts == p) j->parts++; }
  snprintf(j->path, sizeof j->path, "%s", it && it->path ? it->path : "");
  if (!it || !lv_clip_name(&vault, it, j->clip, sizeof j->clip)) j->clip[0] = 0;
  j->gif = it && is_gif(it);
  if ((j->has_pass = k != NULL)) memcpy(j->pass, k, 32);
  snprintf(end, sizeof end, "-%dx%d.lvr", cw, ch);
  if (!it && no_traces) j->file[0] = 0; // (nothing that was browsed is left on the card)
  else lv_keep_path(loop_keep(kind), j->name, end, j->file, sizeof j->file);
  if (l) l->job = 1 + t;
  j->get = get;
  loop_begin(j);
  return 1;
}
// Those that came into the vault while the app runs (saved here, sent over Wi-Fi, synced): each preview made there and then, as
// soon as nothing plays and nobody does anything, whatever page is open, not when its card is first seen. By then it's on the
// memory card, its first moment on the shelf: the next start of the app has it at once
enum { NEW_MOST = 48 };
static struct { uintptr_t key; uint64_t name; int tries; } loop_new[NEW_MOST]; // (the oldest first)
static int loop_nnew, saving; // (saving: web.c)
static void loop_new_gone(int k) { memmove(loop_new + k, loop_new + k + 1, (size_t)(--loop_nnew - k) * sizeof *loop_new); }
static void loop_newcomer(int i) {
  if ((!is_video(&vault.items[i]) && !is_gif(&vault.items[i])) || is_locked(i)) return;
  if (loop_nnew == NEW_MOST) loop_new_gone(0);
  loop_new[loop_nnew].key = item_key(i); loop_new[loop_nnew].name = loop_name(0, i); loop_new[loop_nnew++].tries = 0;
}
static int loop_reshape(int vw, int vh, int i);
static void loop_made(const LoopJob *j) {
  for (int k = 0; k < loop_nnew; k++) if (loop_new[k].name == j->name) {
    if (j->r == LR_STOPPED) return;
    if (j->r == LR_LATER && ++loop_new[k].tries < 6) return;
    const uintptr_t key = loop_new[k].key;
    loop_new_gone(k);
    for (int i = vault.n - 1; j->odd && i >= 0; i--) if (item_key(i) == key) { if (loop_reshape(j->vw, j->vh, i)) loop_newcomer(i); break; } // (not of the shape it was said to be: its card first)
    return;
  }
}
// How far a thread is, and what came of it once it's over
static void loop_follow(LoopJob *j) {
  const int st = flag_get(j->state);
  if (st == LJ_NONE) return;
  if (j->what == LJ_MOMENTS) {
    int left = 0;
    for (int k = 0; k < j->nmo_to; k++) {
      Loop *l = j->mo[k].loop >= 0 ? &loops[j->mo[k].loop] : NULL;
      if (!l) continue;
      const int over = flag_get(j->mo[k].over) || st == LJ_OVER, have = flag_get(j->mo[k].have);
      if (!over) { left = 1; continue; }
      j->mo[k].loop = -1; l->job = 0;
      if (l->dead) { l->dead = 0; loop_drop(l); continue; }
      l->first = flag_get(j->mo[k].over); // (not come to, the thread stopped: looked for again)
      if (have > l->have) { memcpy(l->at, j->mo[k].at, sizeof j->mo[k].at); memcpy(l->look, j->mo[k].look, sizeof j->mo[k].look); l->have = have; }
    }
    if (st == LJ_OVER && !left) j->state = LJ_NONE;
    return;
  }
  if (j->loop < 0) {
    if (st != LJ_OVER) return;
    for (int k = 0; j->what == LJ_THERE && k < j->nask; k++) {
      Loop *l = &loops[j->ask[k].loop];
      if (l->id != j->ask[k].id || l->what != LOOP_NEW || j->r != LR_OK) continue;
      if (j->ask[k].is) l->there = 1; else l->what = LOOP_NOT;
    }
    if (j->what == LJ_THERE) { j->state = LJ_NONE; return; }
    if (j->what == LJ_STRIP) { if (j->r != LR_STOPPED) { strip_done[strip_ndone] = j->name; strip_ndone = (strip_ndone + 1) & 255; } j->state = LJ_NONE; return; }
    if (j->what == LJ_AHEAD) loop_made(j);
    if (j->r != LR_STOPPED && j->r != LR_LATER) { loop_done[loop_ndone] = loop_mark(j->name, j->cw, j->ch); loop_ndone = (loop_ndone + 1) & 63; }
    j->state = LJ_NONE;
    return;
  }
  Loop *l = &loops[j->loop];
  const int have = flag_get(j->have);
  if (have > l->have) { memcpy(l->at, j->at, (size_t)have * sizeof *l->at); memcpy(l->look, j->look, (size_t)have * sizeof *l->look); l->have = have; }
  if (have || st == LJ_OVER) { l->vw = j->vw; l->vh = j->vh; l->odd = j->odd; } // (set before its first picture)
  if (st == LJ_ASKED) {
    if (j->what == LJ_READ || l->dead) return;
    if (drawn_no - l->seen > 30 && j->what == LJ_FIRST) { j->stop = 1; return; } // (nobody sees it any more)
    // (where the part it's at goes, and the one after)
    for (int p = have / j->per; p <= have / j->per + 1 && p < LV_REEL_PARTS && !j->none; p++) {
      if (j->to[p]) continue;
      const int k = p < l->share ? leaf_for(l, p) : LEAF_NONE;
      if (k >= 0) j->to[p] = leaf_mem(k); else if (k == LEAF_NONE) flag_set(j->none, 1);
      if (k < 0) break;
    }
    return;
  }
  l->job = 0;
  if (l->dead) { l->dead = 0; loop_drop(l); j->state = LJ_NONE; return; }
  if (j->what == LJ_READ) {
    if (j->r == LR_OK) { l->what = LOOP_KEPT; l->n = j->n; l->ms = j->ms; l->whole = j->whole; memcpy(l->at, j->at, sizeof l->at); memcpy(l->look, j->look, sizeof l->look); }
    else if (j->r == LR_NOT) { l->what = LOOP_NOT; l->n = 0; }
    else if (j->r == LR_LATER) loop_failed(l, 0);
  } else if (j->r == LR_OK) {
    loop_fine(l->name);
    l->heavy = j->heavy;
    if (j->what == LJ_MAKE) { l->what = j->kept ? LOOP_KEPT : LOOP_ALL; l->n = j->n; l->ms = j->ms; l->whole = j->whole; memcpy(l->at, j->at, sizeof l->at); memcpy(l->look, j->look, sizeof l->look); if (l->have > l->n) l->have = l->n; }
    else if (l->what == LOOP_BAD) l->what = LOOP_NOT;
  } else if (j->r == LR_CANT) { loop_why = j->why; loop_failed(l, 1); LOG("loops: %s %s\n", j->path, j->why); }
  else if (j->r == LR_LATER) loop_failed(l, 0);
  j->state = LJ_NONE;
}
static int moment_due(const Loop *l) { return l->what == LOOP_NEW && !l->job && !l->first && !l->have && l->per >= LOOP_FIRST; }
// One has come into sight that doesn't move yet, and who reads is at something that can wait (the rest of one that plays
// already; the first moments of cards further down): that's left for now
static void moments_hurry(Loop **in, int n) {
  LoopJob *const j = &lj[0];
  if (flag_get(j->state) != LJ_ASKED || j->stop) return;
  if (j->what == LJ_MOMENTS) { for (int k = 0; k < j->nmo_to; k++) if (!flag_get(j->mo[k].over)) return; }
  else if (j->what != LJ_READ || j->kind || j->loop < 0 || loops[j->loop].have < LOOP_FIRST) return;
  for (int k = 0; k < n; k++) if (moment_due(in[k])) { j->stop = 1; return; }
}
// The first moments of the Library's in sight, all at once, and with them those of the cards after, into memory. 1: asked
static int moments_next(Loop **in, int n) {
  LoopJob *const j = &lj[0];
  static uint64_t ahead[LOOP_NEXT]; // (those of the last time)
  if (j->state != LJ_NONE || !loop_thread(0)) return 0;
  int nm = 0, fresh = 0;
  for (int k = 0; k < n && nm < 24; k++) {
    Loop *l = in[k];
    if (!moment_due(l)) continue;
    const int leaf = leaf_for(l, 0);
    if (leaf < 0) { if (leaf == LEAF_SOON && !nm) return 1; continue; }
    j->mo[nm].loop = (int)(l - loops); j->mo[nm].id = l->id; j->mo[nm].cw = l->cw; j->mo[nm].ch = l->ch; j->mo[nm].to = leaf_mem(leaf); j->mo[nm].name = l->name; j->mo[nm].have = j->mo[nm].over = 0;
    l->job = 1; nm++;
  }
  j->nmo_to = nm;
  for (int k = loop_now.n; k < loop_now.n + loop_now.next && nm < 24; k++) {
    const LoopOf o = loop_of(0, loop_now.c[k].at);
    int cw, ch, i = nm - j->nmo_to;
    loop_cell(&o, loop_now.rowh, &cw, &ch);
    j->mo[nm].name = loop_name(0, loop_now.c[k].at); j->mo[nm].cw = cw; j->mo[nm].ch = ch; j->mo[nm].loop = -1; j->mo[nm].to = NULL;
    if (ahead[i] != j->mo[nm].name) { ahead[i] = j->mo[nm].name; fresh = 1; }
    nm++;
  }
  if (!j->nmo_to && !fresh) return 0;
  j->nmo = nm;
  j->what = LJ_MOMENTS; j->loop = -1; j->stop = 0;
  loop_begin(j);
  return 1;
}
// The next thing for who reads: what there is of each and its first part, then the rest of them
static void loop_read_next(Loop **in, const int *at, int n) {
  LoopJob *const j = &lj[0];
  if (j->state != LJ_NONE) return;
  if (n && in[0]->kind == 1) { // (the Browser's: most of them were never here)
    j->nask = 0;
    for (int k = 0; k < n && j->nask < (int)(sizeof j->ask / sizeof *j->ask); k++) {
      Loop *l = in[k];
      char end[32];
      if (l->what != LOOP_NEW || l->job || l->there) continue;
      if (no_traces) { l->what = LOOP_NOT; continue; } // (nothing that was browsed is kept)
      snprintf(end, sizeof end, "-%dx%d.lvr", l->cw, l->ch);
      j->ask[j->nask].loop = (int)(l - loops); j->ask[j->nask].id = l->id; j->ask[j->nask].is = 0;
      lv_keep_path(&WLOOPS, l->name, end, j->ask[j->nask].file, sizeof j->ask->file);
      j->nask++;
    }
    if (j->nask) { if (loop_thread(0)) { j->what = LJ_THERE; j->loop = -1; j->stop = 0; loop_begin(j); } return; }
  }
  for (int k = 0; k < n; k++) {
    Loop *l = in[k];
    if (l->what != LOOP_NEW || l->job) continue;
    if (leaf_for(l, 0) == LEAF_SOON) return;
    loop_ask(0, LJ_READ, l, at[k], l->cw, l->ch, -1);
    return;
  }
  // (the one with the least left to show, two parts of it, as long as there are others: each goes on from its first moment
  //  within a second or so. One after another, whole, the last of a page stood still until all before it had been read)
  int best = -1, due = 0;
  float least = 0;
  for (int k = 0; k < n; k++) {
    const Loop *l = in[k];
    const int parts = loop_parts(l) < l->share ? loop_parts(l) : l->share;
    if (l->what != LOOP_KEPT || l->job || l->have >= l->n || l->have >= parts * l->per || (l->full == parts && drawn_no - l->full_at < 60)) continue;
    const float left = l->have ? l->at[l->have - 1] - (float)l->t : 0;
    if (best < 0 || left < least) { best = k; least = left; }
    due++;
  }
  if (best >= 0) {
    Loop *l = in[best];
    const int parts = loop_parts(l) < l->share ? loop_parts(l) : l->share, from = l->have / l->per, to = due > 1 && from + 2 < parts ? from + 2 : parts;
    int p = from;
    for (; p < to; p++) { const int r = leaf_for(l, p); if (r == LEAF_SOON) return; if (r < 0) break; }
    if (p == from) { l->full = parts; l->full_at = drawn_no; return; } // (no place for more of it just now)
    l->full = 0;
    loop_ask(0, LJ_READ, l, at[best], l->cw, l->ch, -1);
  }
}
// ... and for who makes them. Once those in sight are there, some of the ones after them, onto the memory card
static void loop_make_next(Loop **in, const int *at, int n, int quiet) {
  int best = -1, rank = 9, lacking = 0;
  if (lj[1].state != LJ_NONE || quiet <= 20 || lv_video_any() || !heap_room(12u << 20)) return;
  for (int k = 0; k < n; k++) {
    Loop *l = in[k];
    if (l->what == LOOP_NEW) return; // (what's kept first)
    if (l->job || (l->what != LOOP_NOT && !(l->what == LOOP_BAD && l->again && (int)(frame_no - l->again) >= 0))) continue;
    const int r = l->what == LOOP_BAD ? 3 : l->heavy ? 2 : l->have >= LOOP_LEAST;
    lacking++;
    if (r < rank) { rank = r; best = k; }
  }
  if (best >= 0) {
    Loop *l = in[best];
    if (leaf_for(l, 0) == LEAF_SOON) return;
    loop_ask(1, !rank && lacking > 1 && l->guess > 2 * LOOP_FIRST ? LJ_FIRST : LJ_MAKE, l, at[best], l->cw, l->ch, -1);
    return;
  }
  if (quiet <= 60 || cache_broken) return;
  // (then the frames over the bars of those in sight: one of them is opened next, most likely)
  for (int k = 0; k < loop_now.n && loop_now.kind == 0; k++) {
    const LvItem *it = &vault.items[loop_now.c[k].at];
    const uint64_t name = loop_name(0, loop_now.c[k].at);
    int been = !is_video(it) || !it->path || (it->duration > 0 && it->duration < 4);
    for (int q = 0; q < 256 && !been; q++) been = strip_done[q] == name;
    if (been) continue;
    loop_ask(1, LJ_STRIP, NULL, loop_now.c[k].at, 64, 64, -1);
    return;
  }
  for (int k = loop_now.n; k < loop_now.n + loop_now.next; k++) {
    const LoopOf o = loop_of(loop_now.kind, loop_now.c[k].at);
    int cw, ch, been = 0;
    loop_cell(&o, loop_now.rowh, &cw, &ch);
    const uint64_t m = loop_mark(loop_name(loop_now.kind, loop_now.c[k].at), cw, ch);
    for (int q = 0; q < 64 && !been; q++) been = loop_done[q] == m;
    if (been) continue;
    loop_ask(1, LJ_AHEAD, NULL, loop_now.c[k].at, cw, ch, -1);
    return;
  }
}
// (the newcomers' turn: nobody has touched anything for a second, and the page's own previews are there or on their way)
static void loop_make_new(void) {
  static int idle;
  LoopJob *const j = &lj[1];
  idle = in.touching || in.now || in.pressed || in.lx || in.ly ? 0 : idle + 1;
  if (!loop_nnew || idle < 60 || j->state != LJ_NONE || lv_video_any() || cache_broken || eco_on || lean() || cfg.oneprev || saving || !heap_room(16u << 20)) return;
  for (int i = vault.n - 1; i >= 0; i--) if (item_key(i) == loop_new[0].key) { // (a deleted one's place may be another's by now)
    if (loop_name(0, i) != loop_new[0].name) break;
    const LoopOf o = loop_of(0, i);
    int cw, ch;
    loop_cell(&o, (float)ROW_H, &cw, &ch); // (the Library's row: the Browser puts that back after its own)
    if (cw && ch) loop_ask(1, LJ_AHEAD, NULL, i, cw, ch, -1); else loop_new_gone(0);
    return;
  }
  loop_new_gone(0); // (deleted since)
}
// (a video of the Library that isn't of the shape the vault's list says, or that has none there: written down as it is, as its
//  length is by the player, and the grid laid out by it. 0: the list is being used, later)
static int loop_reshape(int vw, int vh, int i) {
  if (vw <= 0 || vh <= 0 || i < 0 || i >= vault.n) return 1;
  if (!lock_now(&vmx)) return 0;
  char w[16], h[16];
  snprintf(w, sizeof w, "%d", vw); snprintf(h, sizeof h, "%d", vh);
  const int ok = lv_item_set(&vault, i, "width", w) == 0 && lv_item_set(&vault, i, "height", h) == 0;
  pthread_mutex_unlock(&vmx);
  if (ok) { edited(); refilter_wanted = 1; }
  return 1;
}
// What a page has in sight as it's drawn: its video cards, the chosen one first, then `next` more that come after them.
// rowh: how high its rows are meant to be. still: nothing moves the page, and nothing else is waited for; 2 more: its stills are
// all there; 4 more (the Browser's): those in sight are on their way at least, and the page isn't flung
static void loops_seen(int kind, const LoopSeen *c, int n, int next, float rowh, int still) {
  if (eco_on || lean()) n = next = 0;
  if (cfg.oneprev) next = 0;
  if (n > LOOP_SEEN) { n = LOOP_SEEN; next = 0; }
  if (next > LOOP_NEXT) next = LOOP_NEXT;
  loop_now.frame = drawn_no; loop_now.kind = kind; loop_now.list = loop_list(kind); loop_now.n = n; loop_now.next = next; loop_now.rowh = rowh; loop_now.still = still;
  memcpy(loop_now.c, c, (size_t)(n + next) * sizeof *c);
}
// Every frame, after it's drawn, whatever page it was
static void loops_run(void) {
  static int quiet;
  Loop *in[LOOP_SEEN + LOOP_NEXT];
  int at[LOOP_SEEN + LOOP_NEXT], n = 0, all = 0; // (those in sight, and with the Browser's next ones)
  // (another page now; or since its cards were drawn, in this very frame, a new search was begun, an item deleted, the vault
  //  closed: what's noted is of a list that's gone)
  if (loop_now.frame != drawn_no || loop_now.list != loop_list(loop_now.kind)) loop_now.n = loop_now.next = loop_now.still = 0;
  quiet = loop_now.still & 1 ? quiet + 1 : 0;
  // (from the Browser to the Library, or back: its memory's the other's at once. Kept, it stood in the way of the stills)
  static int page = -1, there;
  if (loop_now.frame == drawn_no && loop_now.kind != page) { if (page >= 0) loops_let(page, 1); page = loop_now.kind; }
  there = loop_now.still & 2 ? there + 1 : 0;
  loops_vault();
  for (int k = 0; k < loop_now.n + (loop_now.kind == 1 ? loop_now.next : 0); k++) {
    Loop *l = loop_want(loop_now.kind, &loop_now.c[k], loop_now.rowh);
    if (!l || l->seen == drawn_no) continue;
    l->seen = drawn_no; l->share = 0;
    in[all] = l; at[all++] = loop_now.c[k].at;
    if (k < loop_now.n) n = all;
  }
  if (every(20)) slabs_look();
  // (their shares: a leaf each, then a second one for each in sight that has so many, and so on, as long as there are any)
  int left = slabs_more;
  for (int s = 0; s < SLABS; s++) left += slabs[s].all != NULL;
  left = (left > SLABS ? SLABS : left) * SLAB_N;
  for (int c = 1, more = all > 0; more && left > 0; c++) {
    more = 0;
    for (int k = 0; k < (c == 1 ? all : n) && left > 0; k++) if (loop_parts(in[k]) >= c) { in[k]->share = c; left--; more = 1; }
  }
  for (int t = 0; t < 2; t++) loop_follow(&lj[t]);
  if (loop_now.kind == 0) for (int k = 0; k < n; k++) if (in[k]->odd && !in[k]->job && loop_reshape(in[k]->vw, in[k]->vh, at[k])) { in[k]->odd = 0; in[k]->what = LOOP_BAD; in[k]->again = 0; } // (its card gets another, of its new shape)
  const int go = loop_now.kind == 1 && loop_now.still & 4;
  if (n && loop_now.kind == 0 && there) { moments_hurry(in, n); if (moments_next(in, n)) return; }
  if (n && (there > 2 || go)) loop_read_next(in, at, all); // (the stills first: both come from the same memory card)
  web_loops_run(in, at, loop_now.kind == 1 ? n : 0, loop_now.kind == 1 ? all : 0, quiet, go);
  if (n && loop_now.kind == 0) loop_make_next(in, at, n, quiet);
  loop_make_new();
}

// ---------- on the card ----------
static int loop_pic_at(const Loop *l, int k, double t) { // (which of its pictures is up then; k: from where to look)
  if (k >= l->have || l->at[k] > t) k = 0;
  while (k + 1 < l->have && l->at[k + 1] <= t) k++;
  return k;
}
// Where it goes round: from one of its last pictures to one of its first, the two of all those that follow each other as if
// it were one shot (the light in each part of the picture, before and after), the longest way round of those as good. All of a
// video goes from its end to its start: many are made for it
static int looks_apart(const uint8_t *a, const uint8_t *b) { int d = 0; for (int f = 0; f < LV_REEL_LOOK; f++) d += abs(a[f] - b[f]); return d; }
static void loop_seam(Loop *l) {
  const int n = l->have, all = l->n && n >= l->n, step = n > 90 ? 2 : 1;
  int best = 1 << 30, last = n - 1, first = 0;
  l->seam = n;
  l->jumps = l->tight = 0;
  if (all && l->whole) { l->end = l->ms; l->to = 0; return; }
  const int now = loop_pic_at(l, 0, l->t), next = now + 1 < n ? now + 1 : n - 1, from = n * 3 / 5 > next ? n * 3 / 5 : next;
  l->tight = next > n * 3 / 5;
  for (int e = n - 1; e >= from; e -= step) for (int s = 0; s <= n * 2 / 5; s += step) {
    const int a = s ? looks_apart(l->look[e], l->look[s - 1]) : -1, b = e + 1 < n ? looks_apart(l->look[e + 1], l->look[s]) : -1;
    const int d = (a < 0 && b < 0 ? 2 * looks_apart(l->look[e], l->look[s]) : a < 0 ? 2 * b : b < 0 ? 2 * a : a + b) * 2 + 2 * (n - (e - s));
    if (d < best) { best = d; last = e; first = s; }
  }
  // (as against what's between any two of them that follow each other: more than twice that is seen as a jump)
  int moves = 0;
  for (int k = 1; k < n; k++) moves += looks_apart(l->look[k], l->look[k - 1]);
  const int jump = first && last + 1 < n ? (looks_apart(l->look[last], l->look[first - 1]) + looks_apart(l->look[last + 1], l->look[first])) / 2 : looks_apart(l->look[last], l->look[first]);
  l->jumps = jump * (n - 1) > 2 * moves + 24 * (n - 1);
  l->end = last + 1 < n ? l->at[last + 1] : all ? l->ms : l->at[n - 1] + 33;
  l->to = l->at[first];
}
// One beat of the screen further. Most of the time there's only a part of it here: its first moment, less than half a second,
// and the rest on its way from the memory card or from who makes it. Round and round over that, it shook on its card; now it
// goes on only as fast as more comes, slowing down softly before what's here ends, and is at its full speed again as soon as
// there's enough. A short piece that nothing comes after, not just now, swings to and fro, as a pendulum does, unless its end
// fits its beginning; longer ones go round (loop_seam)
enum { GO_ROUND, GO_WAITS, GO_SWINGS };
#define LOOP_SHORT 2600 // (ms of a video: shorter than that, a jump at its end comes too often)
static void loop_step(Loop *l) {
  const int last = l->at[l->have - 1], parts = l->share <= 0 ? 1 : l->share < loop_parts(l) ? l->share : loop_parts(l), most = l->n ? l->n : l->guess, want = most < parts * l->per ? most : parts * l->per;
  const int comes = l->have < want && l->full != parts && (l->what == LOOP_KEPT || l->what == LOOP_NEW || (l->job && !(l->job == 2 && flag_get(lj[1].none))));
  // (where it goes round is looked for once it's all here, for one of them a screen: with a page of them that's some milliseconds)
  static unsigned looked;
  const int look = !comes && (!l->end || l->seam > l->have || (l->t + LOOP_STEP >= l->end && l->seam != l->have));
  if (comes || (look && looked == drawn_no && l->t + 3 * LOOP_STEP < last)) {
    const double left = last - l->t, fast = left > 0 ? left / 22 : 0;
    l->goes = GO_WAITS;
    l->v += ((fast < LOOP_STEP ? fast : LOOP_STEP) - l->v) * 0.16;
    if (l->v > left) l->v = left > 0 ? left : 0;
    l->t += l->v;
    l->end = 0;
    return;
  }
  const int all = l->n && l->have >= l->n && l->whole;
  if (look) { loop_seam(l); looked = drawn_no; }
  if (!all && last > 1 && last < LOOP_SHORT && (l->jumps || last < 900)) {
    const float half = last * 0.5f, beats = fmaxf(66, 3.14159f * half / (float)LOOP_STEP); // (from one end to the other: a second at least)
    if (l->goes != GO_SWINGS) l->swing = acosf(fmaxf(-1, fminf(1, 1 - (float)l->t / half)));
    l->goes = GO_SWINGS;
    l->swing += 3.14159f / beats;
    if (l->swing > 6.28318f) l->swing -= 6.28318f;
    const double t = half * (1 - cosf(l->swing));
    l->v = t - l->t;
    l->t = t;
    return;
  }
  l->goes = GO_ROUND;
  l->v += (LOOP_STEP - l->v) * 0.16;
  if (l->v > LOOP_STEP * 0.98) l->v = LOOP_STEP;
  l->t += l->v;
  if (l->t >= l->end) { l->t -= l->end - l->to; if (l->t >= l->end) l->t = l->to; l->k = 0; if (l->tight) l->end = 0; }
}
// A video's card about to be drawn: its loop, on to this frame's moment, or NULL. want: it's to move (0: it fades back to its
// still). l->a is how much of it shows: at 1 its still needn't be drawn under it
static Loop *loop_on(int kind, uintptr_t key, int want) {
  Loop *l = NULL, *was = NULL;
  static int from;
  if (eco_on) return NULL;
  loops_vault();
  for (int j = 0; j < LOOPS_MOST; j++) {
    const int k = (from + j) % LOOPS_MOST;
    Loop *c = &loops[k];
    if (!c->id || c->key != key || c->kind != kind || c->dead || c->have < (c->n && c->n < LOOP_LEAST ? c->n : LOOP_LEAST)) continue;
    if (!l || (int)(c->seen - l->seen) > 0) l = c;
    if (c->came && drawn_no - c->drawn <= 2) was = c;
    from = k + 1;
    if (l->came && drawn_no - l->seen <= 1) break;
  }
  if (!l) return NULL;
  // (the cards are of another size now: the one made for the size before goes on until the new one's all there, and that
  //  one goes on from there)
  if (was && was != l && !l->came) {
    if (l->have < (l->n ? l->n : l->guess) && l->have < l->share * l->per) l = was;
    else { l->came = was->came; l->drawn = was->drawn; l->t = was->t; l->t_at = was->t_at; l->a = was->a; l->v = was->v; l->end = 0; }
  }
  if (l->drawn == drawn_no) return l;
  const int away = !l->came || drawn_no - l->drawn > 3;
  if (away && l->came) l->a = want != 0; // (back in sight: as it was)
  else l->a = fmaxf(0, fminf(1, l->a + (want ? ft / 18 : -ft / 12)));
  l->drawn = drawn_no;
  if (l->a <= 0) return NULL;
  if (!l->came) { l->came = now_at(); l->t = l->v = 0; l->t_at = frame_no; l->end = 0; }
  const unsigned gone = away ? 1 : frame_no - l->t_at;
  l->t_at = frame_no;
  for (unsigned k = 0; k < gone && k < 6; k++) loop_step(l);
  live();
  return l;
}
static void loop_pic(const Loop *l, int k, float x, float y, float w, float h, float lift, int on, float a) {
  const int q = k % l->per, leaf = l->leaf[k / l->per];
  if (leaf < 0 || a <= 0.004f) return;
  cover_src_w = l->cw - 2; cover_src_h = l->ch - 2; cover_at_x = q % l->cols * l->cw + 1; cover_at_y = q / l->cols * l->ch + 1; // (its outermost pixels run into the ones beside it)
  draw_cover_lift(leaf_tex(leaf), x, y, w, h, lift, on, RGBA(255, 255, 255, (int)(255 * a + 0.5f)));
  cover_src_w = cover_src_h = cover_at_x = cover_at_y = 0;
}
static void loop_draw(Loop *l, float x, float y, float w, float h, float lift, int on) {
  const float a = cv_soft(l->a);
  const int k = l->k = loop_pic_at(l, l->k, l->t);
  loop_pic(l, k, x, y, w, h, lift, on, a);
  // (the next one comes in the middle of this beat of the screen: as much of it as there'd be to see of it. The slower it goes,
  //  the longer one goes over into the next: at a crawl it's never seen to go picture by picture)
  const int last = k + 1 >= l->have || (l->goes == GO_ROUND && l->at[k + 1] >= l->end), next = last ? loop_pic_at(l, 0, l->to) : k + 1;
  if (last && l->goes != GO_ROUND) return;
  if (cfg.motion != 1) {
    const double then = last ? l->end : l->at[k + 1], gap = then - l->at[k], v = fabs(l->v) < LOOP_STEP ? fabs(l->v) : LOOP_STEP;
    const double over = gap > LOOP_STEP ? LOOP_STEP + (gap - LOOP_STEP) * (1 - v / LOOP_STEP) : LOOP_STEP;
    const float s = (float)((l->t + over - then) / over);
    if (s > 0.06f) loop_pic(l, next, x, y, w, h, lift, on, a * fminf(1, s));
  }
}
// (Settings' words on it: and how many couldn't be made, and why)
static const char *loops_say(void) {
  static char b[160];
  int no = 0;
  for (int k = 0; k < 64; k++) no += loop_bad[k].tries > 0;
  if (!no || !loop_why || cfg.oneprev || cfg.eco) return "Library and Browser: every video on the screen moves on its card, or only the chosen one";
  snprintf(b, sizeof b, "%d video%s can't move on %s card%s yet (the last one %s); tried again later", no, no > 1 ? "s" : "", no > 1 ? "their" : "its", no > 1 ? "s" : "", loop_why);
  return b;
}
