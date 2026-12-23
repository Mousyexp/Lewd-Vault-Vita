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
// An empty screen's mark: its icon, 56 px, in a soft glass circle, popping in, then floating
static void empty_mark(const char *big, float cx, float cy, unsigned col) {
  static unsigned seen, born;
  if (fresh(&seen)) born = frame_no;
  const float e = cv_back(run(born, 26)), bob = eco_on ? 0 : wave(0.04f, 0) * 3; // (floating by fractions of a pixel: whole ones showed as steps)
  SOFT(bob != 0 || e != 1);
  circle(cx, cy + bob + 4, 46 * e, RGBA(0, 0, 0, 40));
  circle(cx, cy + bob, 46 * e, with_alpha(mix_col(SURF2, col, 0.18f), 210));
  gloss(cx, cy + bob, 46 * e, with_alpha(TEXT, 30));
  const int k = icon_find(big);
  if (k >= 0) icon_at(k, 0, cx, cy + bob, (fabsf(e - 1) < 0.015f ? 1 : e) * fmaxf(52, ICONS[k].px), col);
}
