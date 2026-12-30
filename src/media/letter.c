#include "letter.h"
#include "mark.h"
#include <ctype.h>
#include "../core/quick.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_STROKER_H

// ---------- the styles ----------
typedef struct {
  const char *font;
  unsigned char upper;   // (all in capitals)
  signed char lean, tilt; // (how far its letters lean, in hundredths; how far its lines climb, in tenths of a degree)
  signed char track;     // (the room between letters, in hundredths of their size)
  unsigned char edge;    // (its outline, in thousandths of the letters' size; 0: none)
  unsigned char deep;    // (how far it stands out, in thousandths: a dark side below and to the right)
  unsigned char tone;    // (0: white, running into its colour at the foot; 1: its colour, light at the top; 2: white, all of it, its glow coloured)
} Style;
enum { S_BRUSH, S_ROMAN, S_UNCIAL, S_GOTHIC, S_DRIP, S_SCRIPT, S_ROUND, S_FAT, S_TECH, S_SERIF, S_TALL, S_DECO, S_SWASH, S_MARKER };
static const Style ST[LV_LETTER_STYLES] = {
  [S_BRUSH] = {"brush", 0, 0, -20, 0, 55, 0, 0},     // (Kaushan Script)
  [S_ROMAN] = {"roman", 0, 0, 0, 0, 40, 0, 0},       // (Cinzel Decorative)
  [S_UNCIAL] = {"uncial", 0, 0, 0, 0, 45, 0, 1},     // (Uncial Antiqua)
  [S_GOTHIC] = {"gothic", 0, 0, 0, 0, 45, 0, 2},     // (New Rocker)
  [S_DRIP] = {"drip", 0, 0, 0, 2, 45, 0, 1},         // (Creepster)
  [S_SCRIPT] = {"script", 0, 0, -20, 0, 60, 0, 1},   // (Lobster)
  [S_ROUND] = {"round", 0, 0, 0, 0, 60, 0, 1},       // (Righteous)
  [S_FAT] = {"fat", 0, 0, -20, 1, 75, 60, 1},        // (Luckiest Guy)
  [S_TECH] = {"tech", 1, 12, 0, 0, 45, 0, 0},        // (Audiowide)
  [S_SERIF] = {"serif", 0, 0, 0, 0, 40, 0, 0},       // (Abril Fatface)
  [S_TALL] = {"tall", 1, 0, 0, 2, 40, 0, 0},         // (Anton)
  [S_DECO] = {"deco", 0, 0, 0, 0, 40, 0, 0},         // (Limelight)
  [S_SWASH] = {"swash", 0, 0, 0, 0, 50, 0, 1},       // (Berkshire Swash)
  [S_MARKER] = {"comic", 0, 6, -20, 3, 75, 55, 1},   // (Bangers)
};
const char *lv_letter_font(int k) { return k >= 0 && k < LV_LETTER_STYLES ? ST[k].font : NULL; }

static int says(const char *in, const char *words) { // (any of them, as whole words or a word's beginning)
  char w[32];
  for (const char *p = words; *p;) {
    size_t n = strcspn(p, "|");
    snprintf(w, sizeof w, "%.*s", (int)n, p);
    for (const char *q = in; *q; q++) if ((q == in || !isalnum((unsigned char)q[-1])) && !strncasecmp(q, w, n < sizeof w ? n : sizeof w - 1)) return 1;
    p += n + (p[n] == '|');
  }
  return 0;
}
int lv_letter_style(const char *g, const char *title) {
  // (the first that holds: what it's most about)
  static const struct { const char *words; signed char of[4]; } GO[] = {
    {"horror|gore|monster|tentacle|demon|succubus|vampire|zombie|dark", {S_GOTHIC, S_DRIP, S_UNCIAL, S_GOTHIC}},
    {"sci-fi|mecha|robot|cyber|science|space|android", {S_TECH, S_TECH, S_TALL, S_ROUND}},
    {"fantasy|elf|magic|isekai|historical|supernatural|knight|princess|dungeon", {S_ROMAN, S_UNCIAL, S_SWASH, S_ROMAN}},
    {"ntr|netorare|cheating|psychological|thriller|mystery|blackmail|mind|corruption|revenge", {S_SERIF, S_TALL, S_DECO, S_GOTHIC}},
    {"comedy|gyaru|parody|ecchi|harem", {S_FAT, S_MARKER, S_ROUND, S_SCRIPT}},
    {"romance|vanilla|slice|pure|yuri|yaoi|boys|girls", {S_BRUSH, S_SCRIPT, S_SWASH, S_BRUSH}},
    {"milf|office|drama|adult cast|housewife|nurse|maid|work", {S_SERIF, S_DECO, S_SWASH, S_SERIF}},
    {"action|sports|adventure|crime|martial", {S_TALL, S_MARKER, S_TALL, S_BRUSH}},
  };
  static const signed char ANY[8] = {S_BRUSH, S_SERIF, S_ROUND, S_SCRIPT, S_TALL, S_SWASH, S_DECO, S_MARKER};
  unsigned h = 2166136261u;
  for (const char *p = title ? title : ""; *p; p++) if (isalnum((unsigned char)*p)) h = (h ^ (unsigned)tolower((unsigned char)*p)) * 16777619u;
  h ^= h >> 15;
  for (size_t k = 0; g && k < sizeof GO / sizeof *GO; k++) if (says(g, GO[k].words)) return GO[k].of[h & 3];
  return ANY[h & 7];
}

// ---------- what of the name is large ----------
static void tidy_end(char *s) { size_t n = strlen(s); while (n && strchr(" -:~,.\u3000", s[n - 1]) && (n < 3 || s[n - 1] != '.')) s[--n] = 0; }
void lv_letter_split(const char *t, char *a, size_t ac, char *b, size_t bc) {
  if (bc) b[0] = 0;
  while (*t == ' ') t++;
  snprintf(a, ac, "%s", t);
  static const char *const CUT[] = {": ", " ~", " - ", " \u2013 ", " \uff5e", "! ", "? "};
  const char *best = NULL; size_t skip = 0;
  for (size_t k = 0; k < sizeof CUT / sizeof *CUT; k++) {
    const char *p = strstr(a, CUT[k]);
    if (!p) continue;
    const size_t left = (size_t)(p - a), right = strlen(p);
    if (left < 3 || right < 5 || (CUT[k][1] == ' ' && CUT[k][0] != ':' && right < 12)) continue; // ("No! Stop" is one thing)
    if (!best || p < best) { best = p; skip = strlen(CUT[k]); if (CUT[k][0] == '!' || CUT[k][0] == '?') { best = p + 1; skip = 1; } }
  }
  if (best) { const size_t at = (size_t)(best - a); snprintf(b, bc, "%s", a + at + skip); a[at] = 0; }
  else {
    static const char *const END[] = {" the animation", " the motion anime", " - the animation", " ova", " season 2", " 2nd season", " motion anime"};
    const size_t n = strlen(a);
    for (size_t k = 0; k < sizeof END / sizeof *END && !b[0]; k++) { const size_t e = strlen(END[k]); if (n > e + 2 && !strcasecmp(a + n - e, END[k])) { snprintf(b, bc, "%s", a + n - e + 1); a[n - e] = 0; } }
  }
  tidy_end(a); tidy_end(b);
  while (b[0] == '~' || b[0] == '-' || b[0] == ' ') memmove(b, b + 1, strlen(b));
}

// ---------- the lettering ----------
static unsigned next_code(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  unsigned c = *p++;
  int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (more) for (c &= 0x3Fu >> more; more && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3Fu);
  *s = (const char *)p;
  return c == 0x2018 || c == 0xB4 || c == 0x60 ? 0x2019 : c == 0x2014 || c == 0x301C ? 0x2013 : c == 0x2606 || c == 0x2605 || c == 0x2661 || c == 0x2665 || c == 0x266A ? '*' : c;
}
static unsigned big(unsigned c) { return c < 128 ? (unsigned)toupper((int)c) : c >= 0xE0 && c <= 0xFE && c != 0xF7 ? c - 32 : c; }
typedef struct { const Style *st; FT_Face face; int upper; } Pen;
static int glyph_of(const Pen *p, unsigned c) {
  int g = (int)FT_Get_Char_Index(p->face, p->upper ? big(c) : c);
  if (!g && c == 0x2019) g = (int)FT_Get_Char_Index(p->face, '\'');
  return g;
}
// (a line's width at a size of 1000, its letters' own sides; -1: a letter that isn't in the face)
// (up, down: added to, how far it reaches over its foot and under it)
static float line_w(const Pen *p, const char *s, size_t n, float track, float *up, float *down) {
  float x = 0;
  int last = 0;
  for (const char *e = s + n; s < e;) {
    const unsigned c = next_code(&s);
    const int g = glyph_of(p, c);
    if (!g || FT_Load_Glyph(p->face, (FT_UInt)g, FT_LOAD_NO_SCALE)) return -1;
    const float em = 1000.0f / p->face->units_per_EM;
    FT_Vector k = {0, 0};
    if (last && FT_HAS_KERNING(p->face)) FT_Get_Kerning(p->face, (FT_UInt)last, (FT_UInt)g, FT_KERNING_UNSCALED, &k);
    const FT_Glyph_Metrics *m = &p->face->glyph->metrics;
    if (up) { *up = fmaxf(*up, m->horiBearingY * em); *down = fmaxf(*down, (m->height - m->horiBearingY) * em); }
    x += (m->horiAdvance + k.x) * em + track * 10;
    last = g;
  }
  return x - track * 10;
}
typedef struct { uint8_t *fill, *edge; int w, h; float cx, cy, sn, cs; } Sheet; // (turned about cx, cy)
static void stamp(uint8_t *a, int w, int h, const FT_Bitmap *b, int x, int y) {
  for (int j = 0; j < (int)b->rows; j++) {
    if (y + j < 0 || y + j >= h) continue;
    const uint8_t *s = b->buffer + j * b->pitch;
    uint8_t *d = a + (size_t)(y + j) * w;
    for (int i = 0; i < (int)b->width; i++) if (x + i >= 0 && x + i < w && s[i]) { const int v = d[x + i]; d[x + i] = (uint8_t)(v + s[i] * (255 - v) / 255); }
  }
}
// (a line drawn, its foot at x, y: what its letters cover, and that with their outline)
static int line_draw(const Pen *p, FT_Library ft, Sheet *sh, const char *s, size_t n, float x, float y, float size, float track, float edge) {
  if (FT_Set_Char_Size(p->face, 0, (FT_F26Dot6)(size * 64 + 0.5f), 72, 72)) return 0;
  FT_Stroker st = NULL;
  if (edge > 0.2f) { if (FT_Stroker_New(ft, &st)) return 0; FT_Stroker_Set(st, (FT_Fixed)(edge * 64), FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0); }
  const float lean = p->st->lean / 100.0f;
  // (leaning first, then turned with its line)
  FT_Matrix m = {(FT_Fixed)(sh->cs * 65536), (FT_Fixed)((sh->cs * lean - sh->sn) * 65536), (FT_Fixed)(sh->sn * 65536), (FT_Fixed)((sh->sn * lean + sh->cs) * 65536)};
  int last = 0, ok = 1;
  for (const char *e = s + n; s < e && ok;) {
    const int g = glyph_of(p, next_code(&s));
    FT_Glyph gl = NULL, out = NULL;
    if (!g || FT_Load_Glyph(p->face, (FT_UInt)g, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) || FT_Get_Glyph(p->face->glyph, &gl)) { ok = 0; break; }
    if (last && FT_HAS_KERNING(p->face)) { FT_Vector k; if (!FT_Get_Kerning(p->face, (FT_UInt)last, (FT_UInt)g, FT_KERNING_UNFITTED, &k)) x += k.x / 64.0f; }
    // (its own place, turned; y grows downward on the sheet, upward in the letters)
    const float dx = x - sh->cx, dy = y - sh->cy, px = sh->cx + dx * sh->cs + dy * sh->sn, py = sh->cy - dx * sh->sn + dy * sh->cs;
    const float adv = p->face->glyph->linearHoriAdvance / 65536.0f;
    FT_Vector at = {(FT_Pos)(px * 64), (FT_Pos)((sh->h - py) * 64)};
    FT_Glyph_Transform(gl, &m, &at);
    if (st) {
      out = gl;
      if (FT_Glyph_StrokeBorder(&out, st, 0, 0)) out = NULL;
      if (out && !FT_Glyph_To_Bitmap(&out, FT_RENDER_MODE_NORMAL, NULL, 1)) { const FT_BitmapGlyph b = (FT_BitmapGlyph)out; stamp(sh->edge, sh->w, sh->h, &b->bitmap, b->left, sh->h - b->top); }
      if (out) FT_Done_Glyph(out);
    }
    if (!FT_Glyph_To_Bitmap(&gl, FT_RENDER_MODE_NORMAL, NULL, 1)) { const FT_BitmapGlyph b = (FT_BitmapGlyph)gl; stamp(sh->fill, sh->w, sh->h, &b->bitmap, b->left, sh->h - b->top); } else ok = 0;
    FT_Done_Glyph(gl);
    x += adv + track * size / 100;
    last = g;
  }
  if (st) FT_Stroker_Done(st);
  return ok;
}
static unsigned mixed(unsigned a, unsigned b, float u) {
  unsigned c = 0;
  for (int k = 0; k < 24; k += 8) c |= (unsigned)((a >> k & 255) * (1 - u) + (b >> k & 255) * u + 0.5f) << k;
  return c;
}
int lv_letter(const uint8_t *font, size_t fn, int style, const char *title, unsigned tint, int w, int h, LvPixels *out) {
  enum { LINES = 3, WORDS = 14, RIM = 8 };
  memset(out, 0, sizeof *out);
  if (!font || style < 0 || style >= LV_LETTER_STYLES || !title || w < 64 || h < 32) return -1;
  char name[200], sub[200];
  lv_letter_split(title, name, sizeof name, sub, sizeof sub);
  FT_Library ft;
  if (FT_Init_FreeType(&ft)) return -1;
  const Style *st = &ST[style];
  Pen p = {st, NULL, st->upper};
  int r = -1;
  uint8_t *px = NULL, *tmp = NULL, *a = NULL;
  Sheet sh = {.w = w, .h = h};
  if (FT_New_Memory_Face(ft, font, (FT_Long)fn, 0, &p.face)) { FT_Done_FreeType(ft); return -1; }
  // ---- its words, and every way of setting them in up to three lines: the one that covers most of the room ----
  const char *word[WORDS]; int len[WORDS], n = 0;
  for (char *q = name; *q;) {
    while (*q == ' ') q++;
    if (!*q) break;
    if (n == WORDS) { n = WORDS + 1; break; }
    word[n] = q; len[n] = (int)strcspn(q, " "); q += len[n]; n++;
  }
  if (n < 1 || n > WORDS) goto done;
  {
    float ww[WORDS][WORDS], up[WORDS][WORDS], down[WORDS][WORDS]; // (from word i to word j, as one line: how wide, how far up and down from its foot)
    for (int i = 0; i < n; i++) for (int j = i; j < n; j++) { up[i][j] = down[i][j] = 0; if ((ww[i][j] = line_w(&p, word[i], (size_t)(word[j] + len[j] - word[i]), st->track, &up[i][j], &down[i][j])) <= 0 || up[i][j] + down[i][j] <= 0) goto done; }
    const float sb = sub[0] ? 17 : 0, subh = sub[0] ? sb + 6 : 0, climb = fabsf((float)st->tilt) * 0.1f * 0.01745f;
    const float bw = w - 2 * RIM - 90 * (st->lean / 100.0f + st->deep / 1000.0f) - 60 * climb, bh = h - 2 * RIM - subh - climb * bw - 60 * st->deep / 1000.0f;
#define APART 0.045f // (the room between two lines, of the lower one's size)
    float best = -1, size[LINES] = {0}; int cut[LINES + 1] = {0}, lines = 0;
    for (int c1 = 0; c1 < n; c1++) for (int c2 = c1; c2 < n; c2++) { // (a line's last word: c1, c2, then the last of all)
      int from[LINES], to[LINES], k = 0;
      if (c1 < n - 1) { from[k] = 0; to[k++] = c1; if (c2 > c1 && c2 < n - 1) { from[k] = c1 + 1; to[k++] = c2; } else if (c2 > c1) continue; }
      else if (c2 > c1) continue;
      from[k] = k ? to[k - 1] + 1 : 0; to[k++] = n - 1;
      // (each as wide as the room, none much larger than another, all of them as high as there's room for)
      float s[LINES], least = 1e9f, tall = 0;
      for (int i = 0; i < k; i++) { s[i] = 1000 * bw / ww[from[i]][to[i]]; least = fminf(least, s[i]); }
      for (int i = 0; i < k; i++) { s[i] = fminf(s[i], least * 1.55f); tall += s[i] * ((up[from[i]][to[i]] + down[from[i]][to[i]]) / 1000 + (i ? APART : 0)); }
      const float down_ = fminf(1, bh / tall);
      float area = 0;
      for (int i = 0; i < k; i++) { s[i] = fminf(s[i] * down_, 92); area += s[i] * s[i] * ww[from[i]][to[i]]; }
      area *= 1 - 0.05f * (k - 1); // (two that come to the same: the one with fewer lines)
      // (one that ends on a little word of its own reads badly)
      for (int i = 0; i < k; i++) if (from[i] == to[i] && len[from[i]] < 4 && n > 2) area *= 0.7f;
      if (area > best) { best = area; lines = k; for (int i = 0; i < k; i++) { size[i] = s[i]; cut[i] = from[i]; } cut[k] = n; }
    }
    float small = 1e9f;
    for (int i = 0; i < lines; i++) small = fminf(small, size[i]);
    if (!lines || small < 21) goto done;
    // ---- drawn: from its foot up ----
    sh.fill = calloc((size_t)w * h, 1); sh.edge = calloc((size_t)w * h, 1); a = malloc((size_t)w * h); tmp = malloc((size_t)w * h); px = calloc((size_t)w * h, 4);
    if (!sh.fill || !sh.edge || !a || !tmp || !px) goto done;
    const float turn = st->tilt * 0.1f * -0.01745329f; // (climbing)
    sh.sn = sinf(turn); sh.cs = cosf(turn); sh.cx = RIM; sh.cy = h - RIM;
    float most = 0;
    for (int go = 0; ; go++) { // (a swash can reach out further than its letter's said to be wide: a little smaller then, till all of it is in)
      float y = h - RIM - subh;
      most = 0;
      memset(sh.fill, 0, (size_t)w * h); memset(sh.edge, 0, (size_t)w * h);
      for (int i = lines - 1; i >= 0; i--) {
        const int f = cut[i], t = cut[i + 1] - 1;
        const float wide = ww[f][t] * size[i] / 1000;
        most = fmaxf(most, wide);
        if (!line_draw(&p, ft, &sh, word[f], (size_t)(word[t] + len[t] - word[f]), RIM + 1, y - down[f][t] * size[i] / 1000, size[i], st->track, fmaxf(1.6f, size[i] * st->edge / 1000))) goto done;
        y -= size[i] * ((up[f][t] + down[f][t]) / 1000 + APART);
      }
      const int clear = 2 + (int)(size[0] * st->deep / 1000 + 0.5f); // (its side goes on from there)
      int out_ = 0;
      for (int j = 0; j < h; j++) for (int i = w - clear; i < w; i++) out_ |= sh.edge[(size_t)j * w + i] > 24;
      for (int i = 0; i < w; i++) out_ |= sh.edge[i] > 24 || sh.edge[(size_t)w + i] > 24;
      if (!out_ || go == 6) break;
      for (int i = 0; i < lines; i++) size[i] *= 0.955f;
    }
    // ---- and coloured: a glow of its colour, its side, its outline, itself ----
    const size_t all = (size_t)w * h;
    const unsigned night = mixed(0x0A060C, tint, 0.13f);
    const int deep = (int)(size[0] * st->deep / 1000 + 0.5f);
    for (size_t k = 0; k < all; k++) a[k] = sh.edge[k] > sh.fill[k] ? sh.edge[k] : sh.fill[k];
    for (int k = deep; k > 0; k--) lv_lay(px, a, w, h, k, k, mixed(night, tint, 0.28f), 255, 0);
    lv_lay(px, a, w, h, 0, 0, night, 255, 0);
    int top = h, foot = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (sh.fill[(size_t)j * w + i] > 60) { if (j < top) top = j; foot = j; break; }
    for (int j = 0; j < h; j++) { // (a row at a time: its colour runs down it)
      const float u = foot > top ? (j - top) / (float)(foot - top) : 0;
      const unsigned c = st->tone == 2 ? 0xFFFFFF : st->tone == 1 ? mixed(mixed(0xFFFFFF, tint, 0.42f), tint, fmaxf(0, fminf(1, u * 1.15f))) : mixed(0xFFFFFF, mixed(0xFFFFFF, tint, 0.72f), fmaxf(0, u * 1.5f - 0.5f));
      for (int i = 0; i < w; i++) {
        const int on = sh.fill[(size_t)j * w + i];
        if (!on) continue;
        uint8_t *d = px + ((size_t)j * w + i) * 4;
        const int v[3] = {(int)(c >> 16 & 255), (int)(c >> 8 & 255), (int)(c & 255)};
        for (int k = 0; k < 3; k++) d[k] = (uint8_t)((v[k] * on + d[k] * (255 - on)) / 255);
        d[3] = (uint8_t)(on + d[3] * (255 - on) / 255);
      }
    }
    if (sub[0]) { // (what stands under it: small, spaced out, in one line, cut at a word)
      const Style thin = {"", 1, 0, 0, 14, 0, 0, 2};
      Pen q = {&thin, p.face, st != &ST[S_BRUSH] && st != &ST[S_SCRIPT] && st != &ST[S_SWASH] && st != &ST[S_UNCIAL]};
      const float track = q.upper ? 12 : 3, room = fmaxf(most, bw * 0.72f), s = q.upper ? sb * 0.82f : sb;
      memset(sh.fill, 0, all); memset(sh.edge, 0, all);
      sh.sn = 0; sh.cs = 1;
      float sw = line_w(&q, sub, strlen(sub), track, NULL, NULL);
      while (sw > 0 && sw * s / 1000 > room) { char *cutat = strrchr(sub, ' '); if (!cutat) { sw = -1; break; } *cutat = 0; tidy_end(sub); sw = line_w(&q, sub, strlen(sub), track, NULL, NULL); }
      if (sw > 0 && line_draw(&q, ft, &sh, sub, strlen(sub), RIM + 2, h - RIM - 3, s, track, 1.4f)) { lv_lay(px, sh.edge, w, h, 0, 0, night, 235, 0); lv_lay(px, sh.fill, w, h, 0, 0, mixed(0xFFFFFF, tint, 0.18f), 235, 0); }
    }
    for (size_t k = 0; k < all; k++) a[k] = px[k * 4 + 3];
    lv_blur(a, w, h, 3, tmp);
    lv_lay(px, a, w, h, 0, 1, mixed(0x000000, tint, st->tone == 2 ? 0.8f : 0.5f), st->tone == 2 ? 200 : 130, 1);
    lv_unpremultiply(px, all);
    *out = (LvPixels){px, w, h};
    px = NULL; r = 0;
  }
done:
  free(px); free(a); free(tmp); free(sh.fill); free(sh.edge);
  FT_Done_Face(p.face);
  FT_Done_FreeType(ft);
  return r;
}
