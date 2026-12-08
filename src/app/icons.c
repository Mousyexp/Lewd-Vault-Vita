// The app's icons (ui/*.png).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the app's icons (ui/*.png, tools/make-ui-icons.mjs): white glyphs, tinted when drawn ----------
// (found by a hash of the name: one or two compares, not a walk past every icon before it; room for
//  128, there are fifty-odd)
#define UI_ICONS 256
static struct { const char *name; vita2d_texture *t; int tried; } ui_icons[UI_ICONS];
static vita2d_texture *ui_icon(const char *name) {
  unsigned h = 2166136261u;
  for (const char *c = name; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
  int k = h & (UI_ICONS - 1), probes = 0;
  while (ui_icons[k].name && ui_icons[k].name != name && strcmp(ui_icons[k].name, name)) { k = (k + 1) & (UI_ICONS - 1); if (++probes == UI_ICONS) return NULL; }
  if (!ui_icons[k].name) ui_icons[k].name = name;
  if (!ui_icons[k].tried) {
    ui_icons[k].tried = 1;
    char p[96];
    snprintf(p, sizeof p, "app0:ui/%s.png", name);
    ui_icons[k].t = load_png_small(p);
  }
  return ui_icons[k].t;
}
// an icon centred on (cx, cy), at its own size (they're made at the size they're drawn)
static void icon(const char *name, float cx, float cy, unsigned col) {
  DRAW_GUARD(cx, cy);
  vita2d_texture *t = ui_icon(name);
  if (!t) return;
  float w = vita2d_texture_get_width(t), h = vita2d_texture_get_height(t);
  vita2d_draw_texture_tint(t, (int)(cx - w / 2), (int)(cy - h / 2), col);
}
// (the same, drawn larger or smaller: sc times its own size, smoothed)
static void icon_sc(const char *name, float cx, float cy, float sc, unsigned col) {
  DRAW_GUARD(cx, cy);
  vita2d_texture *t = ui_icon(name);
  if (!t) return;
  float w = vita2d_texture_get_width(t) * sc, h = vita2d_texture_get_height(t) * sc;
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  vita2d_draw_texture_tint_scale(t, cx - w / 2, cy - h / 2, sc, sc, col);
}
// (one that pops or beats: scaled only while it moves; at rest it's drawn at its own size, sharp)
static void icon_pop(const char *name, float cx, float cy, float sc, unsigned col) {
  if (fabsf(sc - 1) < 0.015f) icon(name, cx, cy, col); else icon_sc(name, cx, cy, sc, col);
}
// An empty screen's mark: its big icon (56 px) in a soft glass circle, popping in, then floating
static void empty_mark(const char *big, float cx, float cy, unsigned col) {
  static unsigned seen, born;
  if (frame_no - seen > 2) born = frame_no;
  seen = frame_no;
  float u = fminf(1, (frame_no - born) / 18.0f), e = ob_back(u), bob = eco_on ? 0 : roundf(sinf(frame_no * 0.04f) * 3);
  circle(cx, cy + bob + 4, 46 * e, RGBA(0, 0, 0, 40));
  circle(cx, cy + bob, 46 * e, with_alpha(mix_col(SURF2, col, 0.18f), 210));
  circle(cx, cy + bob - 16 * e, 26 * e, with_alpha(TEXT, 10));
  icon_pop(big, cx, cy + bob, e, col);
}
