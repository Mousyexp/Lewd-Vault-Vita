// The app's icons.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// (drawn from the sheet at exactly the size they're asked for: app/ink.c)
// an icon centred on (cx, cy), at its own size
static void icon(const char *name, float cx, float cy, unsigned col) {
  DRAW_GUARD(cx, cy);
  int k = icon_find(name);
  if (k >= 0) icon_at(k, 0, cx, cy, ICONS[k].px, col);
}
// (the same, larger or smaller: sc times its own size)
static void icon_sc(const char *name, float cx, float cy, float sc, unsigned col) {
  DRAW_GUARD(cx, cy, sc);
  int k = icon_find(name);
  if (k >= 0) icon_at(k, 0, cx, cy, ICONS[k].px * sc, col);
}
// (one that pops or beats: smoothly bigger and smaller, at rest exactly its own size)
static void icon_pop(const char *name, float cx, float cy, float sc, unsigned col) { icon_sc(name, cx, cy, fabsf(sc - 1) < 0.015f ? 1 : sc, col); }
// (filled with `fill`, its lines drawn over it in `line`: a solid icon in its colour)
static void icon_filled(const char *name, float cx, float cy, unsigned fill, unsigned line) {
  DRAW_GUARD(cx, cy);
  int k = icon_find(name);
  if (k < 0) return;
  icon_at(k, 1, cx, cy, ICONS[k].px, fill);
  icon_at(k, 0, cx, cy, ICONS[k].px, line);
}
// An empty screen's mark: its big icon (56 px) in a soft glass circle, popping in, then floating
static void empty_mark(const char *big, float cx, float cy, unsigned col) {
  static unsigned seen, born;
  if (frame_no - seen > 2) born = frame_no;
  seen = frame_no;
  float u = fminf(1, (frame_no - born) / 18.0f), e = ob_back(u), bob = eco_on ? 0 : roundf(sinf(frame_no * 0.04f) * 3);
  circle(cx, cy + bob + 4, 46 * e, RGBA(0, 0, 0, 40));
  circle(cx, cy + bob, 46 * e, with_alpha(mix_col(SURF2, col, 0.18f), 210));
  gloss(cx, cy + bob, 46 * e, with_alpha(TEXT, 30));
  icon_pop(big, cx, cy + bob, e, col);
}
