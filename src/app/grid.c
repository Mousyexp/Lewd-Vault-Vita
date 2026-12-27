// The grid: justified rows of cards.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the grid: justified rows ----------
// Each card keeps its picture's shape (a landscape one wide, a portrait one narrow), the cards of a
// row share its height, and each row is stretched to the screen's width (as Photos lays them out). All on
// whole pixels, so their pictures and edges are sharp, and every gap is the same.
static int ROW_H = 168; // (the card size in Filters changes it)
#define JMARGIN 8
typedef struct { float x, y, w, h; } Rect;
typedef struct { Rect *r; short *row; float *shape; int n, cap; float height; unsigned built; } Grid; // (built: one more each time it's laid out)
static float clamp_aspect(float a) { return !(a > 0) ? 0.75f : a < 0.5f ? 0.5f : a > 2.0f ? 2.0f : a; }
static float grid_lpad, grid_tpad; // (room kept at the left; and at the top, for the Library's rows over it)
static int grid_room(Grid *g, int n) { // (for n cards; 0: there's no memory for them, it's empty)
  g->built++;
  if (n + 1 > g->cap) {
    int cap = n + 64;
    Rect *r = realloc(g->r, cap * sizeof *r);
    short *rw = realloc(g->row, cap * sizeof *rw);
    float *sh = realloc(g->shape, cap * sizeof *sh);
    if (r) g->r = r;
    if (rw) g->row = rw;
    if (sh) g->shape = sh;
    if (!r || !rw || !sh) { g->n = 0; g->height = 0; return 0; }
    g->cap = cap;
  }
  g->n = n;
  return 1;
}
static void grid_build(Grid *g, int n, float (*aspect)(int k)) {
  if (!grid_room(g, n)) return;
  // (a vault of 10,000: each one's shape looked at once, and whole pixels by a cast, everything being positive)
  float *const sh = g->shape;
  for (int j = 0; j < n; j++) sh[j] = clamp_aspect(aspect(j));
  const float avail = W - 2 * JMARGIN - grid_lpad, rh = ROW_H;
  int k = 0, row = 0;
  float y = grid_tpad;
  while (k < n) {
    int start = k;
    float sum = 0;
    while (k < n) {
      const float a = sh[k];
      if (k > start && (sum + a) * rh + (k - start) * GAP > avail) {
        // (it doesn't fit: the row is stretched without it, or a little lower with it, whichever comes nearer to the
        //  size asked for, so that rows are about as high as each other)
        const float less = (avail - (k - start - 1) * GAP) / sum, more = (avail - (k - start) * GAP) / (sum + a);
        if (less > rh * 1.25f || less * more > rh * rh) { sum += a; k++; }
        break;
      }
      sum += a;
      k++;
    }
    float h = (avail - (k - start - 1) * GAP) / sum;
    if (k >= n && h > rh) h = rh; // (the last row isn't stretched)
    if (h > rh * 1.25f) h = rh * 1.25f;
    float x = JMARGIN + grid_lpad + 0.5f;
    const float hh = (int)(h + 0.5f);
    const short rw = (short)(row < 32767 ? row : 32767);
    for (int j = start; j < k; j++) {
      const float w = sh[j] * h, x0 = (int)x, x1 = (int)(x + w);
      g->r[j] = (Rect){x0, y, x1 - x0, hh};
      g->row[j] = rw;
      x += w + GAP;
    }
    y += hh + GAP;
    row++;
  }
  g->height = y;
}
// the first card whose bottom is below `top`
static int grid_first(const Grid *g, float top) {
  int lo = 0, hi = g->n;
  while (lo < hi) { int m = (lo + hi) / 2; if (g->r[m].y + g->r[m].h < top) lo = m + 1; else hi = m; }
  // (back to the start of that row)
  while (lo > 0 && lo < g->n && g->row[lo - 1] == g->row[lo]) lo--;
  return lo;
}
// ↑ / ↓: the card in the row above or below nearest the same place across
static int grid_move(const Grid *g, int k, int dir) {
  if (k < 0 || k >= g->n) return k;
  float cx = g->r[k].x + g->r[k].w / 2;
  int want = g->row[k] + dir, best = k;
  float bd = 1e9f;
  for (int j = k + dir; j >= 0 && j < g->n; j += dir) {
    if (g->row[j] == g->row[k]) continue;
    if (g->row[j] != want) break;
    float d = fabsf(g->r[j].x + g->r[j].w / 2 - cx);
    if (d < bd) { bd = d; best = j; }
  }
  return best;
}
