// Cards: what each card of a grid is doing: gliding to a new place, coming in, going, lifted, picked.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- a grid's cards on the move ----------
// A grid is laid out again when something in it goes, when it's sorted or filtered, or its cards get another
// size. The cards that were on the screen glide from where they were to where they are now, others come in one
// after another, and those gone shrink away. What a card is doing is kept for as long as it's on the screen, by
// a key that stays its own whatever its place in the list.
#define CARDS_MAX 96
typedef struct {
  uintptr_t id; unsigned seen; // (id 0: nobody's; seen: the frame it was last drawn in)
  float cx, cy, w, h;          // (where it was then: its middle, its size, on the way or not)
  Pic *pic; unsigned off, len; // (its picture then: what's left of it once it's gone)
  float dx, dy, ds; Spring go; // (gliding: how far off it set out, and how much of that is left, 1 to 0)
  unsigned in, pick_at;        // (coming in: when it begins; picked or let go: when)
  Spring lift, pick;           // (0 to 1: lifted, as the chosen one is; picked, with others)
  unsigned char was_pick, loose; // (loose: it swings a little past its place and back)
  unsigned set_out;              // (when it goes there: 0, at once)
} Card;
typedef struct { Pic *pic; unsigned off, len, at; float cx, cy, w, h; } CardGone;
typedef struct { Card c[CARDS_MAX]; CardGone gone[CARDS_MAX]; int hint, nth, ngone, again; unsigned built, seen; } Cards;
typedef struct { float dx, dy, sc, a; } CardAt; // (moved by, its size, how much of it shows: for its GROUP)

static void card_going(CardGone *g) {
  const float u = run(g->at, 13), e = cv_out2(u);
  if (u >= 1 || g->pic->len != g->len || g->pic->off != g->off) { g->pic = NULL; return; }
  g->pic->used = drawn_no; // (its place in the sheet kept till it's over)
  GROUP(0, 0, 1 - 0.32f * e, g->cx, g->cy, 1 - e);
  draw_cover(&g->pic->tex, g->cx - g->w / 2, g->cy - g->h / 2, g->w, g->h, 0xFFFFFFFFu);
}
// The next change of place goes through the cards as a wave from x, y: the nearest set out first, each swings a little into its place
static struct { unsigned at; float x, y; } cards_wave;
static void cards_wave_from(float x, float y) { cards_wave.at = now_at(); cards_wave.x = x; cards_wave.y = y; }
// The grid's cards are about to be drawn. built: which layout of it this is; anew: all of it is another list
static void cards_begin(Cards *g, unsigned built, int anew) {
  const int up = g->seen && drawn_no - g->seen <= 2;
  if (!up) g->ngone = 0;
  g->again = anew || (up && built != g->built);
  g->built = built; g->seen = drawn_no; g->hint = g->nth = 0;
  int n = 0;
  for (int k = 0; k < g->ngone; k++) { card_going(&g->gone[k]); if (g->gone[k].pic) g->gone[n++] = g->gone[k]; }
  g->ngone = n;
}
// One card, lying at x, y (whole pixels): what it's doing, and where it is meanwhile
static Card *card_here(Cards *g, uintptr_t id, float x, float y, float w, float h, Pic *pic, int picked_now, CardAt *o) {
  int at = -1;
  for (int j = 0, k = g->hint; j < CARDS_MAX; j++, k = k + 1 < CARDS_MAX ? k + 1 : 0) if (g->c[k].id == id) { at = k; break; }
  const int here = at >= 0 && g->c[at].seen && drawn_no - g->c[at].seen <= 2;
  if (at < 0) { at = 0; for (int k = 1; k < CARDS_MAX; k++) if (g->c[k].seen < g->c[at].seen) at = k; } // (the one longest gone makes room)
  Card *c = &g->c[at];
  g->hint = at + 1 < CARDS_MAX ? at + 1 : 0;
  if (!here) { memset(c, 0, sizeof *c); c->id = id; c->was_pick = picked_now != 0; c->pick.x = picked_now != 0; }
  const float cx = x + w / 2, cy = y + h / 2;
  if (g->again && here) {
    const float dx = c->cx - cx, dy = c->cy - cy, ds = w > 1 ? c->w / w - 1 : 0, far = dx * dx + dy * dy;
    if (far > 0.4f || fabsf(ds) > 0.004f) {
      c->go = (Spring){1, far > 1 ? c->go.v * (c->dx * dx + c->dy * dy) / far : 0}; // (sent elsewhere on the way: at the speed it had)
      c->dx = dx; c->dy = dy; c->ds = ds;
      c->loose = cards_wave.at && now_at() - cards_wave.at <= 2;
      c->set_out = c->loose ? now_at() + (unsigned)(hypotf(c->cx - cards_wave.x, c->cy - cards_wave.y) / 75) : 0;
    }
  } else if (g->again) c->in = now_at() + (unsigned)(13 * (1 - expf(-(float)g->nth / 9))) + 1; // (one after another, the later ones closer together: the last sets out a fifth of a second after the first, however many there are)
  g->nth++;
  if (c->set_out && (int)(now_at() - c->set_out) >= 0) c->set_out = 0;
  if (c->set_out) live();
  const float u = c->set_out ? c->go.x : spring(&c->go, 0, 0.25f, c->loose ? 0.62f : 1, 0.0015f);
  float e = 1;
  if (c->in) { e = run(c->in, 18); if (e >= 1) c->in = 0; e = cv_out3(e); }
  *o = (CardAt){c->dx * u, c->dy * u + (1 - e) * 26, (1 + c->ds * u) * (0.9f + 0.1f * e), e};
  c->cx = cx + c->dx * u; c->cy = cy + c->dy * u; c->w = w * (1 + c->ds * u); c->h = h * (1 + c->ds * u);
  c->pic = pic; if (pic) { c->off = pic->off; c->len = pic->len; }
  c->seen = drawn_no;
  if (c->was_pick != (picked_now != 0)) { c->was_pick = picked_now != 0; c->pick_at = now_at(); }
  return c;
}
// All of them drawn: those that were there and aren't any more go
static void cards_end(Cards *g) {
  for (int k = 0; g->again && k < CARDS_MAX; k++) {
    Card *c = &g->c[k];
    if (!c->id || c->seen == drawn_no || drawn_no - c->seen > 2) continue;
    if (c->pic && g->ngone < CARDS_MAX) { g->gone[g->ngone] = (CardGone){c->pic, c->off, c->len, now_at(), c->cx, c->cy, c->w, c->h}; card_going(&g->gone[g->ngone++]); if (!g->gone[g->ngone - 1].pic) g->ngone--; }
    c->id = 0;
  }
  g->again = 0;
}
