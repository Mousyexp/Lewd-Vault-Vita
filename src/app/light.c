// Light: shades, shines, glows, rings and lines, each one smooth shape and one draw.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- shades and shines ----------
// They were a few see-through boxes or discs on top of one another, whose edges showed as lines across
// every glass button and round every glow.
static unsigned mix_col4(unsigned a, unsigned b, float t) { // (a to b, their alphas too)
  unsigned c = 0;
  for (int k = 0; k < 32; k += 8) { float p = a >> k & 255, q = b >> k & 255; c |= (unsigned)(p + (q - p) * t + 0.5f) << k; }
  return c;
}
// A box from colour c0 at its top to c1 `depth` px down (nothing below that), kept inside round corners of r:
// a circle's, or squircle ones as rrect's.
static void shade_box(float x, float y, float w, float h, float r, int squircle, float depth, unsigned c0, unsigned c1) {
  DRAW_GUARD(x, y, w, h, r, depth);
  if (depth > h) depth = h;
  if (r > h / 2) r = h / 2;
  if (r > w / 2) r = w / 2;
  c0 = grp_col(c0); c1 = grp_col(c1);
  if (w <= 0 || depth <= 0 || !((c0 | c1) >> 24)) return;
  enum { K = 9 }; // (rows down a corner, closer together where it curves most)
  float at[K * 2 + 2][2]; // (each row: how far down, how far in from the sides)
  int n = 0;
  static float round_[2][K][2]; static int made; // (the two curves, worked out once: there are dozens of these in a frame)
  if (!made) {
    made = 1;
    for (int s = 0; s < 2; s++) for (int k = 0; k < K; k++) {
      const float an = k * 1.5707963f / K, e = s ? 2 / 3.5f : 1;
      round_[s][k][0] = 1 - powf(cosf(an), e); round_[s][k][1] = 1 - powf(sinf(an), e);
    }
  }
  if (r >= 1) for (int k = 0; k < K; k++) { at[n][0] = r * round_[squircle != 0][k][0]; at[n++][1] = r * round_[squircle != 0][k][1]; }
  at[n][0] = r >= 1 ? r : 0; at[n++][1] = 0;
  if (r >= 1 && depth > h - r) for (int k = K; k >= 0; k--) { at[n][0] = h - at[k][0]; at[n][1] = at[k][1]; n++; }
  else { at[n][0] = h; at[n++][1] = 0; }
  vita2d_color_vertex *m = vita2d_pool_memalign((unsigned)n * 2 * sizeof *m, 16), *v = m;
  if (!m) return;
  for (int k = 0; k < n; k++) {
    float d = at[k][0], in_ = at[k][1];
    if (d > depth) { // (cut there, part way to this row)
      const float u = (depth - at[k - 1][0]) / (d - at[k - 1][0]);
      d = depth; in_ = at[k - 1][1] + (in_ - at[k - 1][1]) * u;
    }
    const unsigned c = mix_col4(c0, c1, d / depth);
    *v++ = (vita2d_color_vertex){x + in_, y + d, 0.5f, c};
    *v++ = (vita2d_color_vertex){x + w - in_, y + d, 0.5f, c};
    if (d >= depth) break;
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)(v - m));
}
// Light from above on something round-cornered: a of 255 along its top, gone `part` of the way down
static void sheen(float x, float y, float w, float h, float r, int squircle, float part, int a) {
  if (a <= 0) return;
  // (rrect's own rules for its corners: a pill made a squircle box, the others a little rounder)
  if (squircle) r = r * 2 >= h - 0.5f && w > h * 1.25f && h >= 16 ? h * 0.42f : r * 1.25f;
  shade_box(roundf(x), roundf(y), roundf(x + w) - roundf(x), roundf(y + h) - roundf(y), r, squircle, h * part, RGBA(255, 255, 255, a), RGBA(255, 255, 255, 0));
}
// Colours one after another down the screen (cs at the heights ys), smoothly from each to the next
static void shade_rows(float x, float w, const float *ys, const unsigned *cs, int n) {
  vita2d_color_vertex *m = vita2d_pool_memalign((unsigned)n * 2 * sizeof *m, 16);
  if (!m) return;
  for (int k = 0; k < n; k++) for (int s = 0; s < 2; s++) m[k * 2 + s] = (vita2d_color_vertex){x + w * s, ys[k], 0.5f, grp_col(cs[k])};
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)n * 2);
}

// ---------- glows and soft shadows ----------
// A soft disc, full in its middle and nothing at its rim, with no edge anywhere: kept on the sheet (a quarter
// of it, as the discs are) and brought to any size.
#define GLOW_D 128
static Ink ink_glow(void) {
  uint32_t key = ink_key(INK_GLOW, 0, GLOW_D);
  Ink *i = ink_find(key);
  if (i->key) return *i;
  const int q = GLOW_D / 2 + 1;
  uint8_t *to;
  i = ink_add(key, q, q, &to);
  if (to)
    for (int y = 0; y < q; y++)
      for (int x = 0; x < q; x++) {
        const float dx = 1 - (x + 0.5f) / (GLOW_D / 2), dy = 1 - (y + 0.5f) / (GLOW_D / 2), t = fminf(1, sqrtf(dx * dx + dy * dy));
        to[y * INK_STRIDE + x] = (uint8_t)((1 - t) * (1 - t) * (1 + 2 * t) * 255 + 0.5f);
      }
  return *i;
}
static void glow(float cx, float cy, float r, unsigned c) {
  DRAW_GUARD(cx, cy, r);
  if (r < 1 || !(c >> 24)) return;
  const Ink i = ink_glow();
  if (!i.w) return;
  const float xs[3] = {cx - r, cx, cx + r}, ys[3] = {cy - r, cy, cy + r}, at[3] = {0, GLOW_D / 2, 0};
  ink_grid(&i, xs, at, 3, ys, at, 3, c);
}
// Light caught on the upper part of a round button (all of it inside the disc)
static void gloss(float cx, float cy, float r, unsigned c) { glow(cx, cy - r * 0.35f, r * 0.65f, c); }
// A soft shadow of a box with corners of r, or light round it: c as far as the box goes, gone `out` px from it.
// Its corner is made at its exact size, as the round corners are.
static Ink ink_soft(int r, int out) {
  uint32_t key = ink_key(INK_GLOW, r + out, (unsigned)out);
  Ink *i = ink_find(key);
  if (i->key) return *i;
  const int far = r + out, q = far + 1;
  uint8_t *to;
  i = ink_add(key, q, q, &to);
  if (to)
    for (int y = 0; y < q; y++)
      for (int x = 0; x < q; x++) {
        const float dx = fmaxf(0, far - x - 0.5f), dy = fmaxf(0, far - y - 0.5f), t = fminf(1, fmaxf(0, (sqrtf(dx * dx + dy * dy) - r) / out));
        to[y * INK_STRIDE + x] = (uint8_t)((1 - t) * (1 - t) * (1 + 2 * t) * 255 + 0.5f);
      }
  return *i;
}
static void glow_box(float x, float y, float w, float h, float r, float out, unsigned c) {
  DRAW_GUARD(x, y, w, h, r, out);
  const float x1 = roundf(x + w), y1 = roundf(y + h);
  x = roundf(x); y = roundf(y); w = x1 - x; h = y1 - y;
  const int o = (int)(out + 0.5f), k = (int)fminf(fminf(r, 96 - o) + 0.5f, fminf(w, h) / 2);
  if (w <= 0 || h <= 0 || o < 1 || k < 0 || !(c >> 24)) return;
  const Ink i = ink_soft(k, o);
  if (!i.w) return;
  const float xs[4] = {x - o, x + k, x1 - k, x1 + o}, ys[4] = {y - o, y + k, y1 - k, y1 + o}, at[4] = {0, k + o, k + o, 0};
  ink_grid(&i, xs, at, 4, ys, at, 4, c);
}

// ---------- a running bar's stripes ----------
// Leaning as a / does, a quarter of the bar's height wide, every half of it: one made at its exact size, set side by side
static Ink ink_stripe(int h) {
  uint32_t key = ink_key(INK_STRIPE, h, 0);
  Ink *i = ink_find(key);
  if (i->key) return *i;
  const float wide = h / 4.0f;
  const int w = (int)ceilf(h + wide);
  uint8_t *to;
  i = ink_add(key, w, h, &to);
  if (to)
    for (int y = 0; y < h; y++, to += INK_STRIDE) {
      float row[320] = {0};
      for (int s = 0; s < 16; s++) {
        const float a = h - (y + (s + 0.5f) / 16), b = a + wide;
        for (int x = (int)a; x < b && x < w; x++) row[x] += (fminf(x + 1, b) - fmaxf(x, a)) / 16;
      }
      for (int x = 0; x < w; x++) to[x] = (uint8_t)(fminf(1, row[x]) * 255 + 0.5f);
    }
  return *i;
}
// (from x to x + w, cut there; `on` px along)
static void stripes(float x, float y, float w, float h, float on, unsigned c) {
  DRAW_GUARD(x, y, w, h, on);
  const int hh = (int)(h + 0.5f);
  if (hh < 4 || hh > 255 || w <= 0 || !(c >> 24)) return;
  const Ink i = ink_stripe(hh);
  if (!i.w) return;
  const float every = hh / 2.0f;
  vita2d_texture_vertex *m = vita2d_pool_memalign((unsigned)((w + i.w) / every + 2) * 6 * sizeof *m, 16), *v = m;
  if (!m) return;
  y = roundf(y);
  for (float at = x - i.w + fmodf(on, every); at < x + w; at += every) {
    const float a = fmaxf(at, x), b = fminf(at + i.w, x + w);
    if (b > a) v = ink_quad(v, a, y, b, y + hh, i.x + (a - at), i.y, i.x + (b - at), i.y + hh);
  }
  if (v > m) vita2d_draw_array_textured(ink_page[i.page].t, SCE_GXM_PRIMITIVE_TRIANGLES, m, (size_t)(v - m), c);
}

// ---------- rings, arcs and lines ----------
// A band along a path, its edges and ends softened over a pixel. They were rows of 30 to 60 dots, a draw each.
typedef struct { float x, y, nx, ny, half; } Rib; // (a place on it, the way across it, half its width there)
static void ribbon(const Rib *p, int n, unsigned c) {
  c = grp_col(c);
  if (!(c >> 24)) return;
  vita2d_color_vertex *m = vita2d_pool_memalign((unsigned)(n * 6 + 4) * sizeof *m, 16), *v = m;
  if (!m || n < 2) return;
  for (int band = 0; band < 3; band++) { // (its soft edge on one side, its body, the soft edge on the other)
    for (int k = 0; k < n; k++) {
      const float out = p[k].half + 0.5f, in_ = fmaxf(0, p[k].half - 0.5f), full = p[k].half >= 0.5f ? 1 : p[k].half * 2;
      const float off[4] = {-out, -in_, in_, out};
      const unsigned body = with_alpha(c, (int)((c >> 24) * full + 0.5f)), none = with_alpha(c, 0);
      for (int s = 0; s < 2; s++) {
        const float d = off[band + s];
        const vita2d_color_vertex a = {p[k].x + p[k].nx * d, p[k].y + p[k].ny * d, 0.5f, band + s == 0 || band + s == 3 ? none : body};
        if (band && !k && !s) { v[0] = v[-1]; v[1] = a; v += 2; } // (from one band's end to the next one's start: triangles of no size)
        *v++ = a;
      }
    }
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)(v - m));
}
// How far something is, along the foot of a box with round corners (r) and inside it: th high, its ends cut as the
// corners are. f: 0 to 1
static void foot_bar(float x, float y, float w, float h, float r, float th, float f, unsigned track, unsigned fill) {
  DRAW_GUARD(x, y, w, h, r, th, f);
  enum { N = 6 };
  track = grp_col(track); fill = grp_col(fill);
  vita2d_color_vertex *m = vita2d_pool_memalign((N * 2 + 1) * 2 * sizeof *m, 16), *v = m;
  if (!m) return;
  f = fminf(1, fmaxf(0, f));
  for (int part = 0; part < 2; part++) {
    for (int k = 0; k < N; k++) {
      const float up = th * (1 - k / (float)(N - 1)), d = r - up, in_ = up >= r ? 0 : r + 0.4f - sqrtf(fmaxf(0, r * r - d * d)); // (how far in the corner is, so high up)
      const float x0 = x + in_, x1 = x + w - in_, xe = part ? fmaxf(x0, fminf(x1, x + w * f)) : x1, yy = y + h - up;
      const vita2d_color_vertex a = {x0, yy, 0.5f, part ? fill : track}, b = {xe, yy, 0.5f, part ? fill : track};
      if (part && !k) { v[0] = v[-1]; v[1] = a; v += 2; } // (from one to the other: triangles of no size)
      *v++ = a; *v++ = b;
    }
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)(v - m));
}
// (what lies under it, down to `foot`: the colour `high` as far up as `tall` above that, `low` at the foot, in between by how high it is)
static void area_under(const Rib *p, int n, float foot, float tall, unsigned high, unsigned low) {
  high = grp_col(high); low = grp_col(low);
  vita2d_color_vertex *m = n < 2 ? NULL : vita2d_pool_memalign((unsigned)n * 2 * sizeof *m, 16);
  if (!m) return;
  const int ah = high >> 24, al = low >> 24;
  for (int k = 0; k < n; k++) {
    const float up = fminf(1, fmaxf(0, (foot - p[k].y) / tall));
    m[k * 2] = (vita2d_color_vertex){p[k].x, p[k].y, 0.5f, with_alpha(high, al + (int)((ah - al) * up))};
    m[k * 2 + 1] = (vita2d_color_vertex){p[k].x, foot, 0.5f, low};
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)n * 2);
}
enum { RIB_CAP = 5, RIB_MOST = 160 };
// (a round end: narrower and narrower across, half its width further on along tx, ty)
static int rib_cap(Rib *p, int n, Rib at, float tx, float ty, int first) {
  for (int k = 0; k < RIB_CAP; k++) {
    const float an = (first ? RIB_CAP - k : k + 1) * 1.5707963f / RIB_CAP, on = (at.half) * sinf(an);
    p[n++] = (Rib){at.x + tx * on, at.y + ty * on, at.nx, at.ny, at.half * cosf(an)};
  }
  return n;
}
// The way round in n places, sine and cosine: a few kept, for the same few rings (round buttons, dots) are drawn in every frame
static const float (*way_round(int n))[2] {
  static struct { int n; unsigned used; float at[RIB_MOST][2]; } kept[8];
  int k = 0;
  for (int i = 0; i < COUNT(kept); i++) { if (kept[i].n == n) { k = i; break; } if (kept[i].used < kept[k].used) k = i; }
  kept[k].used = drawn_no;
  if (kept[k].n != n) { kept[k].n = n; for (int j = 0; j < n; j++) { const float an = (float)j / (n - 1) * 6.2831853f; kept[k].at[j][0] = sinf(an); kept[k].at[j][1] = cosf(an); } }
  return (const float (*)[2])kept[k].at;
}
// Part of a ring, clockwise from its top: from f0 to f1 of the way round; th: half its thickness. The whole way: a ring.
static void arc(float cx, float cy, float r, float th, float f0, float f1, unsigned c) {
  DRAW_GUARD(cx, cy, r, th, f0, f1);
  if (r < 0.5f || th <= 0 || f1 <= f0 || !(c >> 24)) return;
  const int whole = f1 - f0 >= 0.9999f;
  if (whole) f1 = f0 + 1;
  int n = (int)ceilf((f1 - f0) * (10 * sqrtf(r) + 4)) + 1, k = 0; // (never more than a twentieth of a pixel off the curve)
  if (n > RIB_MOST - 2 * RIB_CAP) n = RIB_MOST - 2 * RIB_CAP;
  if (n < 2) n = 2;
  static Rib p[RIB_MOST];
  const float (*all)[2] = whole && f0 == 0 ? way_round(n) : NULL;
  for (int j = 0; j < n; j++) {
    const float an = all ? 0 : (f0 + (f1 - f0) * j / (n - 1)) * 6.2831853f, s = all ? all[j][0] : sinf(an), co = all ? all[j][1] : cosf(an);
    const Rib at = {cx + s * r, cy - co * r, s, -co, th};
    if (!j && !whole) k = rib_cap(p, k, at, -co, -s, 1);
    p[k++] = at;
    if (j == n - 1 && !whole) k = rib_cap(p, k, at, co, s, 0);
  }
  ribbon(p, k, c);
}
static void ring(float cx, float cy, float r, float th, unsigned c) { arc(cx, cy, r, th, 0, 1, c); }
// (a ring seen from the side, rx across and ry up and down)
static void oval(float cx, float cy, float rx, float ry, float th, unsigned c) {
  DRAW_GUARD(cx, cy, rx, ry, th);
  if (rx < 0.5f || ry < 0.5f || th <= 0 || !(c >> 24)) return;
  int n = (int)ceilf(10 * sqrtf(fmaxf(rx, ry)) + 4) + 1;
  if (n > RIB_MOST) n = RIB_MOST;
  static Rib p[RIB_MOST];
  for (int j = 0; j < n; j++) {
    const float an = 6.2831853f * j / (n - 1), s = sinf(an), co = cosf(an);
    float nx = s * ry, ny = -co * rx, l = sqrtf(nx * nx + ny * ny); // (straight out from the curve there)
    p[j] = (Rib){cx + s * rx, cy - co * ry, nx / l, ny / l, th};
  }
  ribbon(p, n, c);
}
// A ray of light: out from cx, cy at the angle an, from r0 to r1, th thick at its start and th1 at its end, gone there
static void ray(float cx, float cy, float an, float r0, float r1, float th, float th1, unsigned c) {
  DRAW_GUARD(cx, cy, an, r0, r1, th);
  c = grp_col(c);
  if (!(c >> 24)) return;
  vita2d_color_vertex *m = vita2d_pool_memalign(6 * sizeof *m, 16);
  if (!m) return;
  const float co = cosf(an), s = sinf(an);
  for (int k = 0; k < 6; k++) { // (across it: one edge, its middle, the other; each from its start to its end)
    const float r = k & 1 ? r1 : r0, t = (k & 1 ? th1 : th) * (k / 2 - 1);
    m[k] = (vita2d_color_vertex){cx + co * r - s * t, cy + s * r + co * t, 0.5f, with_alpha(c, k == 2 ? (int)(c >> 24) : 0)};
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, 6);
}
// A straight line with round ends, th to each side of it
static void line(float x0, float y0, float x1, float y1, float th, unsigned c) {
  DRAW_GUARD(x0, y0, x1, y1, th);
  if (th <= 0 || !(c >> 24)) return;
  float tx = x1 - x0, ty = y1 - y0, len = sqrtf(tx * tx + ty * ty);
  if (len < 0.01f) { tx = 1; ty = 0; } else { tx /= len; ty /= len; }
  Rib p[2 * RIB_CAP + 2];
  const Rib a = {x0, y0, -ty, tx, th}, b = {x1, y1, -ty, tx, th};
  int n = rib_cap(p, 0, a, -tx, -ty, 1);
  p[n++] = a; p[n++] = b;
  n = rib_cap(p, n, b, tx, ty, 0);
  ribbon(p, n, c);
}
