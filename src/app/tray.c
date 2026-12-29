// Trays: the grids' pictures, each exactly its card's size, packed into a few sheets of video memory.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the Library's cards, the Browser's, the video browser's, the comics' covers, Favourites' ----------
// A card's picture is made to its card's size and drawn pixel for pixel: stretched even a little, it
// goes soft. They come in every shape and size, so each takes just its own rows of a 4 MB sheet, one
// after another and round again: a new one goes where the oldest are, stepping over any still being
// drawn. (They were cells of 336 x 168: a portrait filled a third of its own and was stretched from
// 168 rows to as many as 275.) Nothing is made or freed while scrolling, and three sheets hold about
// five screens of any grid.
#define SHEET_PX 1024 // (a sheet: a 1024 x 1024 texture, its memory cut up here)
#define SHEET_BYTES (SHEET_PX * SHEET_PX * 4u)
#define SHEETS 3
#define TRAY_PICS 240
typedef struct {
  vita2d_texture tex;            // (its own few rows of the sheet, as a texture)
  int item;                      // (whose it is; -1: nobody's any more)
  unsigned used, at;             // (the frame it was last drawn in; the one it came in, for its fade-in)
  unsigned off, len;             // (where in its sheet, in bytes; len 0: this entry's free)
  short sheet, ah;               // (ah: the height it was asked for at)
  unsigned char coarse;          // (made from a picture smaller than that: a better one can be had)
} Pic;
typedef struct {
  vita2d_texture *sheet[SHEETS]; // (each made the first time it's needed)
  Pic p[TRAY_PICS];
  int on; unsigned head;         // (the sheet the next one goes in, and where)
  unsigned full_at, nosheet_at;  // (the frame one last found no room, a sheet couldn't be made)
  void (*gone)(int item);        // (told when an item's picture has made room for another)
  int fewer;                     // (sheets it does without: a screen that shows less at a time)
} Tray;
#define TRAY_SHEETS(t) (SHEETS - (t)->fewer)

static Pic *tray_pic(Tray *t, const short *place, int item) {
  int k = place[item];
  return k >= 0 && t->p[k].item == item && t->p[k].len ? &t->p[k] : NULL;
}
// Every picture forgotten (another vault, another search): their places kept until the GPU's done with them
static void tray_forget(Tray *t) { for (int k = 0; k < TRAY_PICS; k++) t->p[k].item = -1; }
// The sheets given back too: what's on screen is asked for again
static void tray_release(Tray *t) {
  for (int k = 0; k < TRAY_PICS; k++) {
    if (t->p[k].len && t->p[k].item >= 0 && t->gone) t->gone(t->p[k].item);
    t->p[k].item = -1; t->p[k].len = 0;
  }
  for (int s = 0; s < SHEETS; s++) if (t->sheet[s]) { free_later(t->sheet[s]); t->sheet[s] = NULL; }
  t->on = 0; t->head = 0;
}
static int tray_sheets(const Tray *t) { int n = 0; for (int s = 0; s < SHEETS; s++) n += t->sheet[s] != NULL; return n; }
static void tray_drop(Tray *t, Pic *p) {
  if (p->item >= 0 && t->gone) t->gone(p->item);
  p->item = -1; p->len = 0;
}
// Whether one is the size its card wants (h: card_pic_h): not smaller, nor so much bigger that it's
// squeezed into it
static int pic_fits(const Pic *p, int h) { return p->ah + 1 >= h && p->ah <= h + h / 8 + 2; }
// How many may be asked for ahead of the screen (n, with room for them all; few or none while video
// memory's too short for every sheet, or they'd push each other out, over and over)
static int tray_ahead(const Tray *t, int n) {
  if (!t->nosheet_at || frame_no - t->nosheet_at > 300) return n;
  int s = tray_sheets(t);
  return s >= TRAY_SHEETS(t) ? n : s == 2 ? n / 3 : 0;
}
// (drawn in one of the last frames: the GPU may be reading it still)
#define PIC_BUSY(p) (drawn_no - (p)->used < 4)
// (one of its sheets made before it's needed, under the loading screen or with nothing going on: 4 MB taken in the middle of a scroll can cost it a frame)
static void tray_ready(Tray *t, int most) {
  _Static_assert(SHEET_PX == 1024, "BIG_OF's");
  if (!big_there(SHEET_PX, SHEET_PX) && big_room(BIG_SHEET)) return; // (a helper's at it: the next time)
  for (int s = 0; s < TRAY_SHEETS(t) && s < most; s++) if (!t->sheet[s]) { if (!t->nosheet_at && !(t->sheet[s] = tex_raw(SHEET_PX, SHEET_PX))) t->nosheet_at = frame_no ? frame_no : 1; return; }
}
// An item's picture put in the tray, its last one's place let go: the entry it's in, or -1 (no room).
// (the drawing thread's alone)
static int tray_put(Tray *t, int item, const LvPixels *px, int ah, int coarse) {
  if (!px->rgba || px->w <= 0 || px->h <= 0 || px->w > SHEET_PX || px->h > SHEET_PX) return -1;
  unsigned stride = ((unsigned)px->w + 7) / 8 * 32, len = stride * (unsigned)px->h, o = t->head, came = frame_no;
  int s = t->on, turns = 0, was = -1;
  for (int k = 0; k < TRAY_PICS; k++) if (t->p[k].len && t->p[k].item == item) { was = k; came = t->p[k].at; } // (it's replaced: no fading in again)
  for (;;) {
    if (o + len > SHEET_BYTES) {
      if (++turns > TRAY_SHEETS(t)) { t->full_at = frame_no; return -1; }
      s = (s + 1) % TRAY_SHEETS(t); o = 0;
    }
    if (!t->sheet[s]) {
      if (t->nosheet_at && frame_no - t->nosheet_at < 300) { o = SHEET_BYTES; continue; }
      t->sheet[s] = tex_raw(SHEET_PX, SHEET_PX);
      if (!t->sheet[s]) { t->nosheet_at = frame_no ? frame_no : 1; o = SHEET_BYTES; continue; }
    }
    unsigned past = 0;
    for (int k = 0; k < TRAY_PICS; k++) {
      const Pic *q = &t->p[k];
      if (q->len && q->sheet == s && q->off < o + len && q->off + q->len > o && PIC_BUSY(q) && q->off + q->len > past) past = q->off + q->len;
    }
    if (!past) break;
    o = past;
  }
  int at = -1, old = -1;
  for (int k = 0; k < TRAY_PICS; k++) {
    Pic *q = &t->p[k];
    if (q->len && q->sheet == s && q->off < o + len && q->off + q->len > o) tray_drop(t, q);
    if (!q->len) at = k;
    else if (!PIC_BUSY(q) && (old < 0 || q->used < t->p[old].used)) old = k;
  }
  if (at < 0) { // (more small ones than there are entries: the one drawn longest ago gives its up)
    if (old < 0) { t->full_at = frame_no; return -1; }
    tray_drop(t, &t->p[old]); at = old;
  }
  t->on = s; t->head = o + len;
  uint8_t *d = (uint8_t *)vita2d_texture_get_datap(t->sheet[s]) + o;
  for (int y = 0; y < px->h; y++) {
    const uint32_t *from = (const uint32_t *)(px->rgba + (size_t)y * px->w * 4);
    uint32_t *to = (uint32_t *)(d + (size_t)y * stride);
    for (int x = 0; x < px->w; x++) to[x] = from[x] | 0xFF000000u;
  }
  if (was >= 0) t->p[was].item = -1;
  Pic *p = &t->p[at];
  memset(p, 0, sizeof *p);
  sceGxmTextureInitLinear(&p->tex.gxm_tex, d, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, px->w, px->h, 0);
  sceGxmTextureSetMinFilter(&p->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&p->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  p->item = item; p->used = drawn_no; p->at = came; p->off = o; p->len = len; p->sheet = (short)s; p->ah = (short)ah; p->coarse = coarse != 0;
  return at;
}

// For lists whose items move about (a card hidden, a source left and come back to): a ticket for each
// picture, that finds it as long as it's still there
typedef struct { int at, id; } PicRef; // (id 0: none)
static PicRef tray_keep(Tray *t, const LvPixels *px, int ah) {
  static int ids;
  if (++ids <= 0) ids = 1;
  int at = tray_put(t, ids, px, ah, 0);
  return (PicRef){at, at < 0 ? 0 : ids};
}
static Pic *tray_find(Tray *t, PicRef r) { return r.id && t->p[r.at].len && t->p[r.at].item == r.id ? &t->p[r.at] : NULL; }
// (to draw it now)
static vita2d_texture *tray_tex(Tray *t, PicRef r) {
  Pic *p = tray_find(t, r);
  if (!p) return NULL;
  p->used = drawn_no;
  return &p->tex;
}
static void tray_let(Tray *t, PicRef r) { Pic *p = tray_find(t, r); if (p) p->item = -1; }

// The size of a card's picture: its own shape (aspect, width over height), whole pixels, just covering
// a w x h card and the few pixels more the card shows on each side while it's the chosen one, so it's
// never stretched for that either
#define CARD_GROW 4
static int card_pic_h(float w, float h, float aspect) { return (int)ceilf(fmaxf(h + 2 * CARD_GROW, (w + 2 * CARD_GROW) / aspect) - 0.01f); }
// (a card in a row of cards all h high: as wide as its picture's shape makes it, from least to most)
static int card_w(int h, float a, int least, int most) { const int w = a > 0 ? (int)(h * a + 0.5f) : most; return a > 1.6f || w > most ? most : w < least ? least : w; }
static int card_pic_w(int h, float aspect) { return (int)ceilf(h * aspect - 0.01f); }
