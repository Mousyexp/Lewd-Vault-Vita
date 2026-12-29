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
// Icon k (filled: its solid shape) in a run of colour from `top` to `foot`: a few strips of it, each a little further along
static unsigned mix_col(unsigned a, unsigned b, float t); // (tabbar.c)
static void icon_run(int k, int filled, float cx, float cy, unsigned top, unsigned foot) {
  DRAW_GUARD(cx, cy);
  if (k < 0) return;
  enum { STRIP = 3 };
  const int px = ICONS[k].px, from = soft_on && px * 2 <= ICON_CELL ? px * 2 : px, by = STRIP * from / px; // (on the move: from one twice the size, as every icon)
  const Ink i = ink_icon(k, from, filled);
  if (!i.w) return;
  const float sc = (float)px / from, x = soft_on ? cx - px / 2.0f : floorf(cx - px / 2.0f + 0.5f), y = soft_on ? cy - px / 2.0f : floorf(cy - px / 2.0f + 0.5f);
  for (int v = 0; v < from; v += by) {
    const int h = v + by > from ? from - v : by;
    const unsigned c = mix_col(top, foot, cv_soft((v + h / 2.0f) / from));
    if (sc == 1) vita2d_draw_texture_tint_part(ink_page[i.page].t, x, y + v, i.x, i.y + v, i.w, h, c);
    else vita2d_draw_texture_tint_part_scale(ink_page[i.page].t, x, y + v * sc, i.x, i.y + v, i.w, h, sc, sc, c);
  }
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
