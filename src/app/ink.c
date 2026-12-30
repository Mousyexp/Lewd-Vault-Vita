// Ink: letters, icons, discs and round corners, each made once at the very size it's drawn.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the sheet ----------
// One see-through picture, a byte a pixel (how much of it is covered). What isn't in it yet is drawn into
// it the first time it's asked for, at the size asked for, and copied from there pixel for pixel ever
// after, in whatever colour: nothing is stretched, so nothing is soft. And a line of text is one draw: vita2d's
// own font made one for each letter, and kept a picture of 256 KB for every size.
// (another one when it's full, made before it's needed (ink_ahead_page): three of them take turns, the one begun anew
//  forgetting what was on it, which comes back as it's asked for: that's hours in, if ever)
#ifndef INK_PX
#define INK_PX 1024
#endif
enum { INK_FONT = 1, INK_SCRIPT, INK_DISC, INK_ROUND, INK_SQUIRCLE, INK_RING, INK_ICON, INK_FILLED, INK_GLOW, INK_STRIPE, INK_RINGSQ, INK_TITLE, INK_PAD };
typedef struct { uint32_t key; short x, y, w, h, left, top, adv; uint8_t page; } Ink; // (left, top, adv: a letter's place by the pen, and how far on the next one is)
#define INK_KINDS 8192
#define INK_PAGES 3
static Ink ink_table[INK_KINDS]; // (found by a hash of what it is; key 0: free)
static int ink_n;
typedef struct { short y, h, x; } InkShelf; // (a row of things about as tall as each other, filled up to x)
static struct { vita2d_texture *t; uint8_t *px; unsigned stride; int foot, shelves; InkShelf shelf[128]; } ink_page[INK_PAGES];
static int ink_now, ink_full;
static uint32_t ink_key(int kind, int size, unsigned code) { return (uint32_t)kind << 28 | (uint32_t)(size & 255) << 20 | (code & 0xFFFFF); }
static Ink *ink_find(uint32_t key) { // (where it is, or the free place it would have)
  unsigned k = key * 2654435769u >> 19;
  while (ink_table[k].key && ink_table[k].key != key) k = (k + 1) & (INK_KINDS - 1);
  return &ink_table[k];
}
static int ink_make_page(int p) {
  int user = 0, cdram = 0, known = mem_free(&user, &cdram) == 0;
  SceKernelMemBlockType was = vita2d_texture_get_alloc_memblock_type();
  if (known && cdram < (int)RESERVE_CDRAM + INK_PX * INK_PX) {
    if (p && user < (int)RESERVE_USER + INK_PX * INK_PX) return 0;
    vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE);
  }
  vita2d_texture *t = vita2d_create_empty_texture_format(INK_PX, INK_PX, SCE_GXM_TEXTURE_FORMAT_U8_R111);
  vita2d_texture_set_alloc_memblock_type(was);
  if (!t) return 0;
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  ink_page[p].t = t; ink_page[p].px = vita2d_texture_get_datap(t); ink_page[p].stride = vita2d_texture_get_stride(t); // (it comes cleared)
  return 1;
}
// (as a frame begins, before anything is drawn: the page in use nearly full, the other one is begun)
static void ink_turn(void) {
  if (!ink_page[ink_now].t || (!ink_full && ink_page[ink_now].foot + INK_PX / 8 <= INK_PX)) return;
  int p = ink_now, n = 0;
  for (int k = 1; k < INK_PAGES; k++) { const int q = (ink_now + k) % INK_PAGES; if (ink_page[q].t || ink_make_page(q)) { p = q; break; } } // (no memory for another: this one, from the start)
  if (!ink_page[p].foot) { ink_now = p; ink_full = 0; LOG("ink: page %d begun, %d on the others\n", p, ink_n); return; } // (nothing was ever on it: nothing to forget, to clear or to wait for)
  Ink *keep = malloc((size_t)ink_n * sizeof *keep);
  if (!keep && ink_n) return;
  for (int k = 0; k < INK_KINDS; k++) if (ink_table[k].key && ink_table[k].page != p) keep[n++] = ink_table[k];
  memset(ink_table, 0, sizeof ink_table);
  for (int k = 0; k < n; k++) *ink_find(keep[k].key) = keep[k];
  LOG("ink: page %d begun, %d of %d kept\n", p, n, ink_n);
  free(keep);
  ink_n = n; ink_now = p; ink_full = 0;
  vita2d_wait_rendering_done(); // (the last frame may still be drawing from it)
  memset(ink_page[p].px, 0, (size_t)ink_page[p].stride * INK_PX);
  ink_page[p].foot = ink_page[p].shelves = 0;
}
// (with nothing going on, or under the loading screen: the next one, once this is half full. Made in the middle of a page it was a frame missed)
static void ink_ahead_page(void) {
  const int p = (ink_now + 1) % INK_PAGES;
  if (ink_page[ink_now].t && !ink_page[p].t && ink_page[ink_now].foot > INK_PX / 2) ink_make_page(p);
}
// a place for something w x h, clear all round it
static int ink_room(int w, int h, int *x, int *y) {
  InkShelf *best = NULL, *s = ink_page[ink_now].shelf;
  int n = ink_page[ink_now].shelves, tall = (h + 2 + 3) & ~3;
  w += 2;
  for (int k = 0; k < n; k++) if (s[k].h >= tall && s[k].x + w <= INK_PX && (!best || s[k].h < best->h)) best = &s[k];
  if ((!best || best->h > tall) && ink_page[ink_now].foot + tall <= INK_PX && n < 128) {
    best = &s[n];
    *best = (InkShelf){(short)ink_page[ink_now].foot, (short)tall, 0};
    ink_page[ink_now].foot += tall; ink_page[ink_now].shelves++;
  }
  if (!best) return 0;
  *x = best->x + 1; *y = best->y + 1;
  best->x = (short)(best->x + w);
  return 1;
}
// Something new, w x h: *to is where its pixels go (all clear; the page's stride a row). With no room left
// it has no pixels and isn't kept: it's asked for again next frame, on the other page.
static Ink *ink_add(uint32_t key, int w, int h, uint8_t **to) {
  static Ink none;
  int x = 0, y = 0;
  *to = NULL;
  if (!ink_page[ink_now].t || ink_n > INK_KINDS * 3 / 4 || (w > 0 && h > 0 && !ink_room(w, h, &x, &y))) { ink_full = 1; none = (Ink){0}; return &none; }
  Ink *i = ink_find(key);
  *i = (Ink){.key = key, .x = (short)x, .y = (short)y, .w = (short)w, .h = (short)h, .page = (uint8_t)ink_now};
  ink_n++;
  if (w > 0 && h > 0) *to = ink_page[ink_now].px + (size_t)y * ink_page[ink_now].stride + x;
  return i;
}
#define INK_STRIDE (ink_page[ink_now].stride)
// (two triangles, x0 y0 to x1 y1 on the screen, from u0 v0 to u1 v1 of the sheet)
static vita2d_texture_vertex *ink_quad(vita2d_texture_vertex *v, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1) {
  u0 /= INK_PX; v0 /= INK_PX; u1 /= INK_PX; v1 /= INK_PX;
  v[0] = (vita2d_texture_vertex){x0, y0, 0.5f, u0, v0}; v[1] = (vita2d_texture_vertex){x1, y0, 0.5f, u1, v0}; v[2] = (vita2d_texture_vertex){x0, y1, 0.5f, u0, v1};
  v[3] = (vita2d_texture_vertex){x0, y1, 0.5f, u0, v1}; v[4] = (vita2d_texture_vertex){x1, y0, 0.5f, u1, v0}; v[5] = (vita2d_texture_vertex){x1, y1, 0.5f, u1, v1};
  return v + 6;
}

// ---------- letters ----------
// Each letter's upright strokes lie on whole pixels, as the font's own instructions have it for a screen
// (version 35 of the interpreter; 40, FreeType's usual one, fits them up and down only: the same stroke is
// sharp in one letter and smeared over two pixels in the next). Whole pixels alone would make small text thin
// and some sizes bold: what a stroke has lost by it, or gained, is put back or taken off on its right side.
static FT_Library ink_ft; static int ink_fitted;
static struct { const char *path; FT_Face face; int size, tried; float weight; uint8_t *mem; size_t n; int st; } ink_font[3] = {{"app0:font.ttf"}, {"app0:script.ttf"}, {"app0:title.ttf"}}; // (DejaVu Sans; Great Vibes, for the titles in script; Nunito, rounded and bold, for every other title. st: 1 its file's being read, 2 it's in mem)
static void ink_read(int f) { // (kept: the letters are read from there. One thread reads it, another that wants it waits)
  int none = 0;
  if (!__atomic_compare_exchange_n(&ink_font[f].st, &none, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { while (flag_get(ink_font[f].st) != 2) sceKernelDelayThread(500); return; }
  ink_font[f].mem = lv_read_all(ink_font[f].path, NULL, &ink_font[f].n);
  flag_set(ink_font[f].st, 2);
}
static void ink_ahead(void) { ink_read(2); ink_read(1); } // (as the app starts, off the drawing thread: the titles')
static FT_Face ink_face(int f, int size) {
  if (!ink_font[f].tried) {
    ink_font[f].tried = 1;
    ink_read(f);
    uint8_t *mem = ink_font[f].mem;
    const size_t n = ink_font[f].n;
    if (!ink_ft && !FT_Init_FreeType(&ink_ft)) { FT_UInt v = 35; ink_fitted = !FT_Property_Set(ink_ft, "truetype", "interpreter-version", &v); }
    if (!mem || !ink_ft || FT_New_Memory_Face(ink_ft, mem, (FT_Long)n, 0, &ink_font[f].face)) { LOG("no font: %s\n", ink_font[f].path); free(mem); ink_font[f].face = NULL; }
  }
  FT_Face face = ink_font[f].face;
  if (face && ink_font[f].size != size && !FT_Set_Pixel_Sizes(face, size, size)) {
    ink_font[f].size = size; ink_font[f].weight = 0;
    if (!f && ink_fitted && !FT_Load_Char(face, 'l', FT_LOAD_NO_HINTING)) { // (an l is one upright stroke)
      float was = face->glyph->metrics.width / 64.0f;
      if (!FT_Load_Char(face, 'l', FT_LOAD_DEFAULT)) ink_font[f].weight = fminf(0.6f, fmaxf(-0.6f, was - face->glyph->metrics.width / 64.0f));
    }
  }
  return face;
}
static const uint8_t INK_FACE[3] = {INK_FONT, INK_SCRIPT, INK_TITLE};
static Ink ink_letter_new(int f, int size, unsigned code, uint32_t key);
#ifdef LV_DEBUG
static uint64_t ink_us; static int ink_fresh; static char ink_new[120]; // (letters drawn into the sheet in this frame, how long they took, and which: each size, with its letters)
static void ink_name(int f, int size, unsigned code) { static int of; const size_t n = strlen(ink_new); if (n > 100) return; if (!n || of != f * 1000 + size) snprintf(ink_new + n, sizeof ink_new - n, " %d:%d ", f, size); of = f * 1000 + size; const size_t m = strlen(ink_new); snprintf(ink_new + m, sizeof ink_new - m, "%c", code > 32 && code < 127 ? (int)code : '?'); }
#endif
static const Ink *ink_letter(int f, int size, unsigned code) { // (good till the next one's asked for)
  static Ink got;
  const uint32_t key = ink_key(INK_FACE[f], size, code);
  const Ink *i = ink_find(key);
  if (i->key) return i;
#ifdef LV_DEBUG
  const uint64_t from = sceKernelGetProcessTimeWide();
  got = ink_letter_new(f, size, code, key);
  ink_us += sceKernelGetProcessTimeWide() - from; ink_fresh++; ink_name(f, size, code);
#else
  got = ink_letter_new(f, size, code, key);
#endif
  return &got;
}
static Ink ink_letter_new(int f, int size, unsigned code, uint32_t key) {
  Ink *i;
  FT_Face face = ink_face(f, size);
  if (f == 2 && (!face || !FT_Get_Char_Index(face, code))) { // (one the titles' face hasn't: the text's, known as its own from then on)
    Ink o = *ink_letter(0, size, code);
    if (o.key && ink_n <= INK_KINDS * 3 / 4) { o.key = key; *ink_find(key) = o; ink_n++; }
    return o;
  }
  if (!face || FT_Load_Char(face, code, FT_LOAD_RENDER)) return (Ink){0};
  const FT_GlyphSlot g = face->glyph;
  const int w = (int)g->bitmap.width, h = (int)g->bitmap.rows, k = (int)(ink_font[f].weight * 256);
  uint8_t *to;
  i = ink_add(key, w && k > 0 ? w + 1 : w, h, &to);
  i->left = (short)g->bitmap_left; i->top = (short)g->bitmap_top; i->adv = (short)(g->advance.x >> 6);
  if (to)
    for (int y = 0; y < h; y++, to += INK_STRIDE) {
      const uint8_t *from = g->bitmap.buffer + y * g->bitmap.pitch;
      for (int x = 0; x < i->w; x++) {
        int a = x < w ? from[x] : 0;
        if (k > 0 && x) a += from[x - 1] * k / 256 * (255 - a) / 255;
        else if (k < 0) { int next = x + 1 < w ? from[x + 1] : 0; if (next < a) a += (a - next) * k / 256; }
        to[x] = (uint8_t)a;
      }
    }
  return *i;
}
static unsigned utf8_next(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  unsigned c = *p++;
  int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (more) for (c &= 0x3F >> more; more && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3F);
  *s = (const char *)p;
  return c;
}
// ---------- the Vita's buttons, in a line of text ----------
// ✕ ○ △ □ in any text are drawn as the buttons they are: a dark disc, the symbol on it in its own colour, whatever the
// text's is (they're as faded as it is, no more). Ⓛ Ⓡ: the shoulder buttons. Ⓢ Ⓔ: START and SELECT. ↔ ↕ ⇦ ⇧ ⇨ ⇩ ✣: the
// D-pad, the ways that are meant lit. (A plain arrow, ← → ↑ ↓, stays an arrow: "Filter → Saves")
enum { PAD_NOT, PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, PAD_SQUARE, PAD_L, PAD_R, PAD_START, PAD_SELECT, PAD_WAYS }; // (PAD_WAYS + 1 left, 2 up, 4 right, 8 down)
static int pad_of(unsigned c) {
  if (c < 0x2194 || c > 0x2723) return PAD_NOT;
  switch (c) {
    case 0x2715: return PAD_CROSS;
    case 0x25CB: return PAD_CIRCLE;
    case 0x25B3: return PAD_TRIANGLE;
    case 0x25A1: return PAD_SQUARE;
    case 0x24C1: return PAD_L;
    case 0x24C7: return PAD_R;
    case 0x24C8: return PAD_START;
    case 0x24BA: return PAD_SELECT;
    case 0x2194: return PAD_WAYS + 1 + 4;
    case 0x2195: return PAD_WAYS + 2 + 8;
    case 0x2723: return PAD_WAYS + 1 + 2 + 4 + 8;
    case 0x21E6: return PAD_WAYS + 1;
    case 0x21E7: return PAD_WAYS + 2;
    case 0x21E8: return PAD_WAYS + 4;
    case 0x21E9: return PAD_WAYS + 8;
  }
  return PAD_NOT;
}
static int ink_text_w(int f, int size, const char *s);
static void ink_text(int f, float x, float y, unsigned col, int size, const char *s);
static const char *pad_word(int p) { return p == PAD_L ? "L" : p == PAD_R ? "R" : p == PAD_START ? "START" : p == PAD_SELECT ? "SELECT" : NULL; }
static int pad_word_size(int p, int size) { return p == PAD_L || p == PAD_R ? (size * 88 + 50) / 100 : size < 13 ? 9 : (size * 72 + 50) / 100; }
static int pad_h(int size) { return (size * 13 + 5) / 10; }
static int pad_w(int p, int size) { // (a word's button is as wide as its word)
  const int h = pad_h(size);
  if (p == PAD_L || p == PAD_R) return h * 5 / 4;
  return pad_word(p) ? ink_text_w(0, pad_word_size(p, size), pad_word(p)) + h * 2 / 3 : h;
}
static int pad_adv(int p, int size) { return pad_w(p, size) + 2; }
// How far x, y (from its middle, in px) lies outside its edge; inside: less than 0
static float pad_box(float x, float y, float w, float h, float r) { // (a box w x h either way from its middle, its corners r)
  const float qx = fabsf(x) - w + r, qy = fabsf(y) - h + r;
  return hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - r;
}
static float pad_line(float x, float y, float ax, float ay, float bx, float by) { // (how far from the line a to b)
  const float dx = bx - ax, dy = by - ay, k = fminf(1, fmaxf(0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)));
  return hypotf(x - ax - k * dx, y - ay - k * dy);
}
static float pad_edge(int p, float x, float y, float w, float r) {
  if (p < PAD_L) return hypotf(x, y) - r;
  if (p == PAD_L || p == PAD_R) return pad_box(x, y, w, r, y < 0 && (x < 0) == (p == PAD_L) ? r * 0.95f : r * 0.5f); // (rounder at the Vita's own corner)
  if (p < PAD_WAYS) return pad_box(x, y, w, r, r);
  return fminf(pad_box(x, y, r, r * 0.38f, r * 0.16f), pad_box(x, y, r * 0.38f, r, r * 0.16f));
}
static float pad_sign(int p, float x, float y, float r) {
  const float half = fmaxf(0.8f, r * 0.105f); // (half a stroke)
  if (p == PAD_CROSS) return fminf(pad_line(x, y, -r * 0.37f, -r * 0.37f, r * 0.37f, r * 0.37f), pad_line(x, y, -r * 0.37f, r * 0.37f, r * 0.37f, -r * 0.37f)) - half;
  if (p == PAD_CIRCLE) return fabsf(hypotf(x, y) - r * 0.48f) - half;
  if (p == PAD_SQUARE) return fabsf(pad_box(x, y, r * 0.41f, r * 0.41f, r * 0.05f)) - half;
  if (p == PAD_TRIANGLE) {
    const float top = -r * 0.54f, foot = r * 0.33f, side = r * 0.5f;
    return fminf(pad_line(x, y, -side, foot, side, foot), fminf(pad_line(x, y, 0, top, side, foot), pad_line(x, y, 0, top, -side, foot))) - half;
  }
  float d = 1e3f;
  for (int k = 0; k < 4 && p > PAD_WAYS; k++) { // (a little arrowhead on each arm that's meant)
    if (!((p - PAD_WAYS) >> k & 1)) continue;
    const float out = k == 0 ? -x : k == 1 ? -y : k == 2 ? x : y, across = fabsf(k & 1 ? x : y);
    d = fminf(d, fmaxf(r * 0.42f - out, (out - r * 0.86f) * 0.53f + across * 0.85f));
  }
  return d;
}
// Its body, the light along its edge (from above), and its sign: each made once, as everything here is
static Ink pad_part(int p, int size, int part) {
  const uint32_t key = ink_key(INK_PAD, size, (unsigned)(p << 2 | part));
  Ink *i = ink_find(key);
  if (i->key) return *i;
  const int w = pad_w(p, size), h = pad_h(size);
  uint8_t *to;
  i = ink_add(key, w, h, &to);
  for (int y = 0; to && y < h; y++, to += INK_STRIDE)
    for (int x = 0; x < w; x++) {
      const float px = x + 0.5f - w / 2.0f, py = y + 0.5f - h / 2.0f, e = pad_edge(p, px, py, w / 2.0f, h / 2.0f), in = fminf(1, fmaxf(0, 0.5f - e));
      const float a = part == 0 ? in : part == 1 ? in * fminf(1, fmaxf(0, 1.6f + e)) * (1 - 0.7f * (y + 0.5f) / h) : fminf(1, fmaxf(0, 0.5f - pad_sign(p, px, py, h / 2.0f)));
      to[x] = (uint8_t)(a * 255 + 0.5f);
    }
  return *i;
}
static const unsigned PAD_COL[5] = {0, 0xF0B482, 0x6A66FF, 0xA6E246, 0xE07CF6}; // (blue, red, green, pink: as on the buttons themselves)
static void pad_draw(int p, float x, float y, unsigned col, int size) { // (where a letter would go: y, the line's foot)
  const int h = pad_h(size), a = (int)(col >> 24), seen = a * (510 - a) / 255; // (a hint's words are faint: its buttons less so)
  const float m = grp_soft(), mid = y - size * 0.365f, y0 = soft_on ? mid - h / 2.0f : floorf(mid - h / 2.0f + 0.5f); // (level with the capitals)
  for (int part = 0; part < (pad_word(p) ? 2 : 3); part++) {
    const Ink i = pad_part(p, size, part);
    vita2d_texture_vertex *v = i.w ? vita2d_pool_memalign(6 * sizeof *v, 16) : NULL;
    if (!v) return;
    ink_quad(v, x + 1 - m, y0 - m, x + 1 + i.w + m, y0 + i.h + m, i.x - m, i.y - m, i.x + i.w + m, i.y + i.h + m);
    const unsigned c = part == 0 ? 0x302729 : part == 1 ? 0xFFFFFF : p < PAD_L ? PAD_COL[p] : 0xF4EEF0;
    vita2d_draw_array_textured(ink_page[i.page].t, SCE_GXM_PRIMITIVE_TRIANGLES, v, 6, c | (unsigned)(part == 1 ? seen * 120 / 255 : seen) << 24);
  }
  if (pad_word(p)) {
    const int s = pad_word_size(p, size), w = pad_w(p, size);
    ink_text(0, x + 1 + (w - ink_text_w(0, s, pad_word(p))) / 2, y0 + (int)(h / 2.0f + s * 0.365f + 0.5f), 0xF4EEF0 | (unsigned)seen << 24, s, pad_word(p));
  }
}
static int ink_text_w(int f, int size, const char *s) {
  int x = 0, most = 0;
  while (*s) {
    unsigned c = utf8_next(&s);
    if (c == '\n') { x = 0; continue; }
    const int p = pad_of(c);
    x += p ? pad_adv(p, size) : ink_letter(f, size, c)->adv;
    if (x > most) most = x;
  }
  return most;
}
static void ink_text(int f, float x, float y, unsigned col, int size, const char *s) {
  int n = 0;
  float pen = x;
  for (const char *q = s; *q; q++) n += (*q & 0xC0) != 0x80;
  vita2d_texture_vertex *v = n ? vita2d_pool_memalign((unsigned)n * 6 * sizeof *v, 16) : NULL, *from = v;
  if (!v) return;
  const float m = grp_soft(); // (between pixels: with the clear line round each letter, so its edges are smooth)
  vita2d_texture *t = NULL;
  while (*s && n--) {
    unsigned c = utf8_next(&s);
    if (c == '\n') { pen = x; y += size; continue; }
    const int p = pad_of(c);
    if (p) { pad_draw(p, pen, y, col, size); pen += pad_adv(p, size); continue; }
    const Ink *const i = ink_letter(f, size, c);
    if (i->w && i->h) {
      if (t != ink_page[i->page].t) { // (one draw for each page they're on: nearly always one)
        if (v > from) vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLES, from, v - from, col);
        t = ink_page[i->page].t; from = v;
      }
      float x0 = pen + i->left, y0 = y - i->top;
      v = ink_quad(v, x0 - m, y0 - m, x0 + i->w + m, y0 + i->h + m, i->x - m, i->y - m, i->x + i->w + m, i->y + i->h + m);
    }
    pen += i->adv;
  }
  if (v > from) vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLES, from, v - from, col);
}

// ---------- discs and round corners ----------
// A drawing given a coordinate that isn't a number, or is absurdly far off: not drawn (NaN or a huge
// value reaching the GPU draws garbage over the whole screen). Debug builds say who asked.
static unsigned bad_draws;
#define BAD1(v) (!isfinite(v) || fabsf(v) > 20000.0f)
#define DRAW_GUARD(...) do { \
    float g_[] = {__VA_ARGS__}; \
    for (unsigned g_i = 0; g_i < sizeof g_ / sizeof *g_; g_i++) { \
      if (!BAD1(g_[g_i])) continue; \
      if (bad_draws++ < 40) { LOG("bad draw in %s from %p: arg %u = %f\n", __func__, __builtin_return_address(0), g_i, (double)g_[g_i]); } \
      return; \
    } \
  } while (0)
// How much of each pixel a disc of d px covers: its top left quarter and a line past its middle, for the
// other three are the same turned over. squircle: the continuous curve of iOS's buttons (|x|^3.5 + |y|^3.5
// = 1), where a circle's quarter meets the straight edge with a corner you can see. add: 1, or -1 to
// take it off again, `in` px further in (a ring)
static void ink_cover(float *to, int q, int d, float in, int squircle, float add) {
  const float mid = d / 2.0f, r = mid - in;
  for (int y = 0; y < q; y++)
    for (int s = 0; s < 16; s++) { // (16 lines a pixel; along each, to the last bit)
      float h = fabsf(mid - (y + (s + 0.5f) / 16)) / r;
      if (h >= 1) continue;
      float a = mid - r * (squircle ? powf(1 - powf(h, 3.5f), 1 / 3.5f) : sqrtf(1 - h * h)), b = d - a;
      for (int x = (int)a; x < q && x < b; x++) to[y * q + x] += (fminf(x + 1, b) - fmaxf(x, a)) * add / 16;
    }
}
#define INK_DISC_MAX 128 // (bigger ones, a few glows and ripples, are the 256 one, scaled)
static Ink ink_corner(int kind, int d, int thick) {
  uint32_t key = ink_key(kind, thick, (unsigned)d);
  Ink *i = ink_find(key);
  if (i->key) return *i;
  int q = (d + 1) / 2 + 1;
  float *c = calloc((size_t)q * q, sizeof *c);
  if (!c) return (Ink){0};
  const int sq = kind == INK_SQUIRCLE || kind == INK_RINGSQ;
  ink_cover(c, q, d, 0, sq, 1);
  if (thick) ink_cover(c, q, d, thick, sq, -1);
  uint8_t *to;
  i = ink_add(key, q, q, &to);
  if (to)
    for (int y = 0; y < q; y++)
      for (int x = 0; x < q; x++) {
        // (a box's corner: full right where its straight sides go on from it)
        int side = (kind == INK_ROUND || kind == INK_SQUIRCLE) && (x >= (d - 1) / 2 || y >= (d - 1) / 2);
        to[y * INK_STRIDE + x] = side ? 255 : (uint8_t)(fminf(1, fmaxf(0, c[y * q + x])) * 255 + 0.5f);
      }
  free(c);
  return *i;
}
// a strip of triangles over a grid of nx x ny lines, each at xs, ys on the screen and us, vs in i
static void ink_grid(const Ink *i, const float *xs, const float *us, int nx, const float *ys, const float *vs, int ny, unsigned c) {
  const int n = (ny - 1) * nx * 2 + (ny - 2) * 2;
  vita2d_texture_vertex *m = vita2d_pool_memalign((unsigned)n * sizeof *m, 16), *v = m;
  if (!m) return;
  for (int j = 0; j < ny - 1; j++) {
    const float v0 = (i->y + vs[j]) / INK_PX, v1 = (i->y + vs[j + 1]) / INK_PX;
    if (j) { // (from the end of one row to the start of the next: triangles of no size)
      *v++ = (vita2d_texture_vertex){xs[nx - 1], ys[j], 0.5f, 0, 0};
      *v++ = (vita2d_texture_vertex){xs[0], ys[j], 0.5f, 0, 0};
    }
    for (int k = 0; k < nx; k++) {
      const float u = (i->x + us[k]) / INK_PX;
      *v++ = (vita2d_texture_vertex){xs[k], ys[j], 0.5f, u, v0};
      *v++ = (vita2d_texture_vertex){xs[k], ys[j + 1], 0.5f, u, v1};
    }
  }
  vita2d_draw_array_textured(ink_page[i->page].t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)n, c);
}
static void circle(float cx, float cy, float r, unsigned c) {
  DRAW_GUARD(cx, cy, r);
  if (r <= 0) return;
  float x = cx - r, y = cy - r, w = r * 2, sc = 1, m = 0;
  int d = (int)(w + 0.5f);
  if (d >= 1 && d <= INK_DISC_MAX && fabsf(w - d) < 0.1f && fabsf(x - roundf(x)) < 0.1f && fabsf(y - roundf(y)) < 0.1f) { x = roundf(x); y = roundf(y); w = d; m = grp_soft(); }
  else { // (between pixels, as it moves or grows: a bigger one brought to size, its soft edge a pixel wider than itself)
    d = w <= INK_DISC_MAX ? ((int)ceilf(w) + 1) & ~1 : 256;
    sc = d / w; m = sc > 1 ? 1 / sc : 1;
  }
  const Ink i = ink_corner(INK_DISC, d, 0);
  if (!i.w) return;
  const float xs[3] = {x - m, x + w / 2, x + w + m}, ys[3] = {y - m, y + w / 2, y + w + m}, at[3] = {-m * sc, d / 2.0f, -m * sc};
  ink_grid(&i, xs, at, 3, ys, at, 3, c);
}
// A box with round corners: a disc's quarters at its corners, r across, its middle in between, on whole
// pixels: its sides are sharp wherever it is. One draw, where it was three rectangles and four pictures:
// each card, chip, bar and button is one or more of these, a hundred and more on a busy screen.
// (as it moves or grows by fractions of a pixel, its sides are softened over a pixel instead)
static void ink_box(int kind, float x, float y, float w, float h, float r, unsigned c) {
  float x1 = x + w, y1 = y + h, m = 0;
  if (w <= 0.25f || h <= 0.25f) return;
  if (grp_soft()) m = 1;
  else { x1 = roundf(x1); y1 = roundf(y1); x = roundf(x); y = roundf(y); }
  if (x1 < x + 1) x1 = x + 1; // (a thin line, always there)
  if (y1 < y + 1) y1 = y + 1;
  w = x1 - x; h = y1 - y;
  int d = (int)(r * 2 + 0.5f);
  if (d > w) d = (int)w;
  if (d > h) d = (int)h;
  if (d < 2) { vita2d_draw_rectangle(x, y, w, h, c); return; }
  const int made = d <= INK_DISC_MAX ? d : 256;
  const Ink i = ink_corner(kind, made, 0);
  if (!i.w) { vita2d_draw_rectangle(x, y, w, h, c); return; }
  if (m > 0 && made > d) m = (float)d / made;
  const float q = d / 2.0f, e = -m * made / d, xs[4] = {x - m, x + q, x1 - q, x1 + m}, ys[4] = {y - m, y + q, y1 - q, y1 + m}, at[4] = {e, made / 2.0f, made / 2.0f, e};
  ink_grid(&i, xs, at, 4, ys, at, 4, c);
}
// A rounded rectangle, its corners squircles. A pill (a chip, a button rounded right round) is made a
// squircle-cornered box: it reads as the box you can press, its corners no longer cut away.
static float rrect_r(float w, float h, float r) { return r * 2 >= h - 0.5f && w > h * 1.25f && h >= 16 ? h * 0.42f : r * 1.25f; } // (rounder corners all round)
static void rrect(float x, float y, float w, float h, float r, unsigned c) {
  DRAW_GUARD(x, y, w, h, r);
  ink_box(INK_SQUIRCLE, x, y, w, h, rrect_r(w, h, r), c);
}
// (the same with circular corners: the tab bar's pill and its bubble, which are round)
static void rrect_round(float x, float y, float w, float h, float r, unsigned c) {
  DRAW_GUARD(x, y, w, h, r);
  ink_box(INK_ROUND, x, y, w, h, r, c);
}

// The outline of a rounded box, 3 px thick, its outer corners r across; sq: rrect's corners, not a circle's
static void ring_r(float x, float y, float w, float h, float r, int sq, unsigned c) {
  DRAW_GUARD(x, y, w, h, r);
  float x1 = x + w, y1 = y + h;
  const float e = grp_soft(); // (its edges softened as it moves)
  if (!e) { x1 = roundf(x1); y1 = roundf(y1); x = roundf(x); y = roundf(y); }
  int q = (int)(fminf(r, fminf(x1 - x, y1 - y) / 2) + 0.01f); // (whole pixels: a few sizes of corner, each made once)
  if (q > INK_DISC_MAX / 2) q = INK_DISC_MAX / 2;
  const Ink i = q >= 5 ? ink_corner(sq ? INK_RINGSQ : INK_RING, q * 2, 3) : (Ink){0};
  if (!i.w) { rrect(x, y, x1 - x, 3, 1, c); rrect(x, y1 - 3, x1 - x, 3, 1, c); return; }
  vita2d_texture_vertex *m = vita2d_pool_memalign(8 * 6 * sizeof *m, 16), *v = m;
  if (!m) return;
  const float xs[4] = {x - e, x + q, x1 - q, x1 + e}, ys[4] = {y - e, y + q, y1 - q, y1 + e}, us[4] = {i.x - e, i.x + q, i.x + q, i.x - e}, vs[4] = {i.y - e, i.y + q, i.y + q, i.y - e};
  for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) if (j != 1 || k != 1) v = ink_quad(v, xs[k], ys[j], xs[k + 1], ys[j + 1], us[k], vs[j], us[k + 1], vs[j + 1]); // (all but its middle)
  vita2d_draw_array_textured(ink_page[i.page].t, SCE_GXM_PRIMITIVE_TRIANGLES, m, v - m, c);
}
static void ring9(float x, float y, float w, float h, unsigned c) { ring_r(x, y, w, h, 16, 0, c); } // (round a card)

// ---------- the app's icons (ui/icons.png, tools/make-ui-icons.mjs) ----------
// White shapes, all in one picture, four times the size they're laid out at; the size a screen asks for
// is made from there.
#include "icon_table.h"
static uint8_t *icon_art; static int icon_art_tried;
static const uint8_t *icon_cell(int k) { return icon_art + (size_t)(ICONS[k].cell / ICON_COLS) * ICON_CELL * ICON_COLS * ICON_CELL + ICONS[k].cell % ICON_COLS * ICON_CELL; }
static void icons_load(void) {
  if (icon_art_tried) return;
  icon_art_tried = 1;
  size_t n = 0;
  uint8_t *png = lv_read_all("app0:ui/icons.png", NULL, &n);
  int w = 0, h = 0;
  icon_art = png ? lv_decode_grey(png, n, &w, &h) : NULL;
  free(png);
  if (icon_art && (w != ICON_COLS * ICON_CELL || h < (ICON_CELLS + ICON_COLS - 1) / ICON_COLS * ICON_CELL)) { free(icon_art); icon_art = NULL; }
  if (!icon_art) LOG("no icons\n");
}
static int icon_find(const char *name) { // (its number in ICONS, or -1. Where the name lies says which it was the last time: that one's looked at first)
  static struct { const char *of; short k; } was[64];
  typeof(was[0]) *p = &was[(unsigned)(uintptr_t)name * 2654435769u >> 26];
  if (p->of == name && !strcmp(name, ICONS[p->k].name)) return p->k;
  int lo = 0, hi = NICONS - 1;
  while (lo <= hi) {
    int k = (lo + hi) / 2, c = strcmp(name, ICONS[k].name);
    if (!c) { p->of = name; p->k = (short)k; return k; }
    if (c < 0) hi = k - 1; else lo = k + 1;
  }
  LOG("no icon called %s\n", name);
  return -1;
}
// (filled in: its outline's inside made solid. The art is flooded from its edges; whatever the flood can't
//  reach is inside the shape)
static int icon_fill(const uint8_t *art, uint8_t *to) {
  enum { N = ICON_CELL };
  short *st = malloc(N * N * 4 * sizeof *st);
  if (!st) return 0;
  memset(to, 255, N * N);
  int n = 0;
  #define TRY(i) do { int i_ = (i); if (to[i_] == 255 && art[i_ / N * N * ICON_COLS + i_ % N] < 128) { to[i_] = 254; st[n++] = (short)i_; } } while (0)
  for (int k = 0; k < N; k++) { TRY(k); TRY((N - 1) * N + k); TRY(k * N); TRY(k * N + N - 1); }
  while (n) {
    int i = st[--n], x = i % N;
    if (x) TRY(i - 1);
    if (x < N - 1) TRY(i + 1);
    if (i >= N) TRY(i - N);
    if (i < N * (N - 1)) TRY(i + N);
  }
  #undef TRY
  free(st);
  for (int i = 0; i < N * N; i++) if (to[i] == 254) to[i] = art[i / N * N * ICON_COLS + i % N];
  return 1;
}
static Ink ink_icon(int k, int px, int filled) {
  uint32_t key = ink_key(filled ? INK_FILLED : INK_ICON, px, (unsigned)k);
  Ink *i = ink_find(key);
  if (i->key) return *i;
  icons_load();
  if (!icon_art) return (Ink){0};
  const uint8_t *art = icon_cell(k);
  int stride = ICON_CELL * ICON_COLS;
  if (filled) {
    static uint8_t solid[ICON_CELL * ICON_CELL];
    if (!icon_fill(art, solid)) return (Ink){0};
    art = solid; stride = ICON_CELL;
  }
  uint8_t *to;
  i = ink_add(key, px, px, &to);
  if (!to) return *i;
  // (each new pixel: all it lies on, by how much of it is on it)
  const float s = ICON_CELL / (float)px, all = 1 / (s * s);
  for (int y = 0; y < px; y++) {
    float row[ICON_CELL] = {0}, y0 = y * s, y1 = y0 + s;
    for (int j = (int)y0; j < ICON_CELL && j < y1; j++) {
      const float part = fminf(y1, j + 1) - fmaxf(y0, j);
      const uint8_t *a = art + j * stride;
      for (int x = 0; x < ICON_CELL; x++) row[x] += a[x] * part;
    }
    for (int x = 0; x < px; x++) {
      float x0 = x * s, x1 = x0 + s, sum = 0;
      for (int j = (int)x0; j < ICON_CELL && j < x1; j++) sum += row[j] * (fminf(x1, j + 1) - fmaxf(x0, j));
      to[y * INK_STRIDE + x] = (uint8_t)fminf(255, sum * all + 0.5f);
    }
  }
  return *i;
}
// Icon k, its middle at cx, cy, brought to w x h px from a bigger one, smoothly: while it moves
static void icon_moving(int k, int filled, float cx, float cy, float w, float h, unsigned c) {
  const int own = ICONS[k].px;
  int from = fmaxf(w, h) <= own ? own : own * 2;
  if (from > ICON_CELL) from = ICON_CELL;
  const Ink i = ink_icon(k, from, filled);
  if (i.w) vita2d_draw_texture_tint_part_scale(ink_page[i.page].t, cx - w / 2, cy - h / 2, i.x, i.y, i.w, i.h, w / from, h / from, c);
}
// The same, `want` px across. At a size that stays (its own, or the one it had a frame ago) it's made at
// that size and put on whole pixels: sharp. One that grows, pops or beats is smoothly scaled as long as it does.
static void icon_at(int k, int filled, float cx, float cy, float want, unsigned c) {
  static struct { uint32_t key; float want; unsigned at; } last[256];
  if (k < 0 || want < 0.5f) return;
  int px = (int)(want + 0.5f), still = fabsf(want - ICONS[k].px) < 0.01f;
  if (px > ICON_CELL) px = ICON_CELL;
  if (!still) {
    uint32_t key = ink_key(filled ? INK_FILLED : INK_ICON, px, (unsigned)k);
    int at = (int)(key * 2654435769u >> 24);
    still = last[at].key == key && last[at].want == want && drawn_no - last[at].at <= 1;
    last[at].key = key; last[at].want = want; last[at].at = drawn_no;
  }
  if (!still || soft_on || want > ICON_CELL + 0.5f) { icon_moving(k, filled, cx, cy, want, want, c); return; }
  const Ink i = ink_icon(k, px, filled);
  if (i.w) vita2d_draw_texture_tint_part(ink_page[i.page].t, floorf(cx - px / 2.0f + 0.5f), floorf(cy - px / 2.0f + 0.5f), i.x, i.y, i.w, i.h, c);
}
// Icon k at its own size, turned about its middle (an arrow that points elsewhere once its list is open)
static void icon_turned(int k, float cx, float cy, float turn, unsigned c) {
  if (k < 0) return;
  if (fabsf(turn) < 0.002f) { icon_at(k, 0, cx, cy, ICONS[k].px, c); return; }
  const Ink i = ink_icon(k, ICONS[k].px, 0);
  if (i.w) vita2d_draw_texture_part_tint_scale_rotate(ink_page[i.page].t, cx, cy, i.x, i.y, i.w, i.h, 1, 1, turn, c);
}
// The same, `sc` times its size: a piece of an icon that's put together of a few, on its way somewhere
static void icon_piece(int k, float cx, float cy, float sc, float turn, unsigned c) {
  if (k < 0 || !(c >> 24)) return;
  const Ink i = ink_icon(k, ICONS[k].px * 2 > ICON_CELL ? ICON_CELL : ICONS[k].px * 2, 0);
  if (i.w) vita2d_draw_texture_part_tint_scale_rotate(ink_page[i.page].t, cx, cy, i.x, i.y, i.w, i.h, sc * ICONS[k].px / i.w, sc * ICONS[k].px / i.w, turn, c);
}
static void ink_start(void) {
  if (!ink_make_page(0)) LOG("no memory for the letters\n");
  for (int k = 0; k < LOTS; k++) lot_make(k); // (the small pictures' memory, before anything's shown: base.c)
  icons_load();
}
