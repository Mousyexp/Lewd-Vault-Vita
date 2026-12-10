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
// (an icon filled in: its outline's inside made solid, once per icon, kept beside it. The white line
//  glyphs are flooded from their edges; whatever the flood can't reach is inside the shape)
static struct { const char *name; vita2d_texture *t; } ui_filled[64];
static vita2d_texture *ui_icon_filled(const char *name) {
  int k;
  for (k = 0; k < 64 && ui_filled[k].name; k++) if (ui_filled[k].name == name || !strcmp(ui_filled[k].name, name)) return ui_filled[k].t;
  if (k == 64) return NULL;
  ui_filled[k].name = name;
  vita2d_texture *src = ui_icon(name);
  if (!src) return NULL;
  int w = vita2d_texture_get_width(src), h = vita2d_texture_get_height(src);
  vita2d_texture *t = tex_new(w, h);
  if (!t) return NULL;
  const uint8_t *sd = vita2d_texture_get_datap(src); unsigned ss = vita2d_texture_get_stride(src);
  uint8_t *d = vita2d_texture_get_datap(t); unsigned ds = vita2d_texture_get_stride(t);
  uint8_t *out = calloc(w * h, 1); int *st = malloc(sizeof(int) * w * h * 4);
  if (!out || !st) { free(out); free(st); return NULL; }
  int sp = 0;
  #define UIF_A(x, y) sd[(y) * ss + (x) * 4 + 3]
  for (int x = 0; x < w; x++) { st[sp++] = x; st[sp++] = (h - 1) * w + x; }
  for (int y = 0; y < h; y++) { st[sp++] = y * w; st[sp++] = y * w + w - 1; }
  while (sp) { // (the outside: everything the edges reach without crossing the line)
    int i = st[--sp], x = i % w, y = i / w;
    if (out[i] || UIF_A(x, y) >= 110) continue;
    out[i] = 1;
    if (x > 0) st[sp++] = i - 1; if (x < w - 1) st[sp++] = i + 1;
    if (y > 0) st[sp++] = i - w; if (y < h - 1) st[sp++] = i + w;
  }
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint8_t *q = d + y * ds + x * 4;
      q[0] = q[1] = q[2] = 255;
      q[3] = out[y * w + x] ? UIF_A(x, y) : 255;
    }
  #undef UIF_A
  free(out); free(st);
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return ui_filled[k].t = t;
}
// (filled with `fill`, its lines drawn over it in `line`: a solid icon in its colour)
static void icon_filled(const char *name, float cx, float cy, unsigned fill, unsigned line) {
  DRAW_GUARD(cx, cy);
  vita2d_texture *f = ui_icon_filled(name);
  if (!f) { icon(name, cx, cy, fill); return; }
  float w = vita2d_texture_get_width(f), h = vita2d_texture_get_height(f);
  vita2d_draw_texture_tint(f, (int)(cx - w / 2), (int)(cy - h / 2), fill);
  icon(name, cx, cy, line);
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
