// Milked (the PC's "appreciated": the list's columns keep that name): a heart of glass that fills up and spills over. The picture on
// its own is an icon ("milked"); here it's put together of its pieces, so that what's in it can rise, slosh, run over and drip.
// (part of main.c's one translation unit: #included there, in order; see main.c)

#define MILK RGBA(255, 247, 240, 255)
#define MILK_N 84     // (how long the large one's there, in the screen's pictures)
#define MILK_FULL 20  // (when it runs over)
// (the icon's square is 24 across. In it: the heart from 4.9 to 19.8 down, its middle at 12; a drip goes over its glass, at 17.8 down to 20.8)
#define MILK_MID 12.0f
#define MILK_RUN 17.8f

// One of its pieces between the lines y0 and y1 of the 24
static void milk_piece(int k, int from, float cx, float cy, float ux, float uy, float y0, float y1, unsigned c) {
  const Ink i = ink_icon(k, from, 0);
  vita2d_texture_vertex *m = i.w && y1 > y0 && (c >> 24) ? vita2d_pool_memalign(4 * sizeof *m, 16) : NULL;
  if (!m) return;
  for (int n = 0; n < 4; n++) {
    const float x = n & 1 ? 24 : 0, y = n & 2 ? y1 : y0;
    m[n] = (vita2d_texture_vertex){cx + (x - MILK_MID) * ux, cy + (y - 12.4f) * uy, 0.5f, (i.x + x / 24 * i.w) / INK_PX, (i.y + y / 24 * i.h) / INK_PX};
  }
  vita2d_draw_array_textured(ink_page[i.page].t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, 4, c);
}
// What's in it, up to `level` (0 empty, 1 to the brim), its surface a wave `amp` high, `ph` of the way along; drop: so much lower
static void milk_fill(int k, int from, float cx, float cy, float ux, float uy, float level, float amp, float ph, float drop, unsigned c) {
  enum { N = 18 };
  const Ink i = ink_icon(k, from, 0);
  vita2d_texture_vertex *m = i.w && level > 0 && (c >> 24) ? vita2d_pool_memalign((N + 1) * 2 * sizeof *m, 16) : NULL;
  if (!m) return;
  for (int n = 0; n <= N; n++) {
    const float x = 2.6f + n * (18.8f / N), at = 19.8f - 14.9f * level + drop + amp * (sinf(x * 0.52f + ph) + 0.35f * sinf(x * 1.1f - ph * 1.7f)), y = fminf(20.4f, fmaxf(4.2f, at)), u = (i.x + x / 24 * i.w) / INK_PX;
    m[n * 2] = (vita2d_texture_vertex){cx + (x - MILK_MID) * ux, cy + (y - 12.4f) * uy, 0.5f, u, (i.y + y / 24 * i.h) / INK_PX};
    m[n * 2 + 1] = (vita2d_texture_vertex){m[n * 2].x, cy + (20.4f - 12.4f) * uy, 0.5f, u, (i.y + 20.4f / 24 * i.h) / INK_PX};
  }
  vita2d_draw_array_textured(ink_page[i.page].t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (N + 1) * 2, c);
}
// The whole of it, the heart's middle at (cx, cy), px the size of the icon it would be, sx and sy times that. run_: how far what's run
// over has got down its side (0 none, 1 to where it drips from)
static void milk_heart(float cx, float cy, float px, float sx, float sy, float level, float amp, float ph, float run_, unsigned glass, unsigned milk) {
  DRAW_GUARD(cx, cy, px, sx, sy, level, amp);
  static int in_ = -2, rim, over;
  if (in_ == -2) { in_ = icon_find("milk_in"); rim = icon_find("milk_glass"); over = icon_find("milk_run"); }
  const int from = px <= 44 ? 48 : ICON_CELL;
  const float ux = px * sx / 24, uy = px * sy / 24;
  SOFT(1);
  milk_piece(in_, from, cx, cy, ux, uy, 4, 20.4f, with_alpha(glass, (int)((glass >> 24) * 0.16f))); // (the glass, empty)
  milk_fill(in_, from, cx, cy, ux, uy, level, amp, ph, 0, mix_col4(milk, with_alpha(glass, (int)(milk >> 24)), 0.24f));
  milk_fill(in_, from, cx, cy, ux, uy, level, amp * 0.8f, ph + 1.1f, 1.5f, milk); // (the light on its surface: under that it's whole)
  milk_piece(rim, from, cx, cy, ux, uy, 3, 21.6f, glass);
  if (run_ <= 0) return;
  // (over the glass, with its shade beside it, so that it stands out from what's behind)
  const float y = 11.4f + 9.8f * cv_01(run_), sway = 0.02f * px / 24 * sinf(ph * 0.7f);
  for (int k = 0; k < 2; k++) {
    const unsigned c = k ? milk : with_alpha(mix_col(glass, RGBA(60, 10, 34, 255), 0.35f), (int)((milk >> 24) * 0.55f));
    const float dx = k ? sway : sway - 0.7f * ux, dy = k ? 0 : 0.5f * uy;
    milk_piece(over, from, cx + dx, cy + dy, ux, uy, 11, y, c);
    if (y > 13 && y < 18.6f) circle(cx + dx + (MILK_RUN - MILK_MID) * ux, cy + dy + (y - 12.4f) * uy, 1.25f * uy, c);
  }
}
static void milk_drop(float x, float y, float px, float vx, float vy, unsigned c) { // (its point trails behind it)
  static int k = -2;
  if (k == -2) k = icon_find("milk_drop");
  if (px > 1) icon_piece(k, x, y, px / ICONS[k].px, atan2f(-vx, vy), c);
}

// What's heard with it (sounds/milk.wav, the same in every pack)
static void sfx_milk(void) { static int last; sfx_stop(last); last = sfx_ex(SFX_MILK, 256, 100, 0, 0); } // (one at a time)
// (once more while the last one's there: it's nearly full, and runs over at once)
static unsigned milk_more(unsigned was) { const unsigned now = now_at(); return was && now - was < MILK_N ? now - (MILK_FULL - 5) : now; }

// The large one, over a picture: a heart of glass springs up, fills, swells and runs over: drops thrown up out of it, what's over the
// rim down its side and dripping, its name under it. x, y: its middle; px: how large; n: how many times now. 0: it's over
static int milk_show(float x, float y, float px, unsigned at, int n) {
  if (!at) return 0;
  const float t = run(at, MILK_N) * MILK_N, o = t - MILK_FULL;
  if (t >= MILK_N) return 0;
  SOFT(1);
  const float in_ = cv_01(t / 4), out = cv_in2(cv_part(t, 62, MILK_N)), a = in_ * (1 - out), u = px / 24;
  const float up = popped(t + 1, 24), jolt = o > 0 ? expf(-o / 9) * cosf(o * 0.42f) : 0, swell = 0.07f * cv_part(t, 8, MILK_FULL) * (o < 0 ? 1 : 0);
  const float sx = up * (1 + swell + 0.17f * jolt), sy = up * (1 + swell * 0.5f - 0.13f * jolt);
  const float level = 1.12f * cv_soft(cv_part(t, 3, MILK_FULL)) - 0.24f * cv_soft(cv_part(o, 16, 46)), slosh = 0.35f + 1.5f * expf(-fabsf(t - 10) / 8) + (o > 0 ? 1.1f * expf(-o / 12) : 0);
  y += 10 * out;
  glow(x, y, px * (0.95f + 0.25f * cv_bump(cv_part(o, -4, 20))), with_alpha(ACC, (int)(120 * a)));
  if (o > 0 && o < 26) { // (it runs over: a ring goes out from it)
    const float e = cv_out3(o / 26);
    ring(x, y, px * (0.42f + 0.72f * e), px * 0.05f * (1 - e) + 0.4f, with_alpha(mix_col(MILK, ACC, 0.35f), (int)(210 * (1 - e) * a)));
  }
  milk_heart(x + 1, y + 4, px, sx, sy, 0, 0, 0, 0, RGBA(20, 6, 14, (int)(110 * a)), 0); // (its shadow)
  const float r1 = cv_soft(cv_part(o, 1, 15));
  milk_heart(x, y, px, sx, sy, level, slosh, t * 0.3f, r1, with_alpha(mix_col(ACC, RGBA(255, 255, 255, 255), 0.3f), (int)(255 * a)), with_alpha(MILK, (int)(255 * a)));
  for (int k = 0; k < 4; k++) { // (and drips from where it's got to)
    const float d = o - 13 - k * 9;
    if (d <= 0 || d > 24) continue;
    const float fall = 0.05f * d * d * u * 0.9f, grow = cv_01(d / 5);
    milk_drop(x + (MILK_RUN - MILK_MID) * u * sx, y + 8.6f * u + fall, px * 0.3f * grow, 0, 1, with_alpha(MILK, (int)(255 * a * (1 - cv_in2(d / 24)))));
  }
  if (o > 0 && o < 44) for (int k = 0; k < 18; k++) { // (thrown up out of its top, each its own way, and down again)
    const float d = o - (k % 3) * 1.5f, q = d / (30 + k * 5 % 12);
    if (d <= 0 || q >= 1) continue;
    const float an = (k - 8.5f) * 0.125f, v = u * (1.05f + 0.13f * (k * 7 % 6)), vx = sinf(an) * v, vy = -cosf(an) * v + 0.062f * u * d;
    milk_drop(x + (k - 8.5f) * 0.55f * u + vx * d, y - 6.5f * u - cosf(an) * v * d + 0.031f * u * d * d, px * (0.17f + 0.045f * (k * 5 % 4)) * (1 - 0.35f * q), vx, vy, with_alpha(k % 4 == 3 ? mix_col(MILK, ACC, 0.45f) : MILK, (int)(255 * a * (1 - cv_in3(q)))));
  }
  if (o > -4) { // (what it's called, and how many times)
    const float w = popped(o + 4, 24), wy = y + px * 0.62f;
    char s[32];
    if (n > 1) snprintf(s, sizeof s, "Milked \u00d7%d", n); else snprintf(s, sizeof s, "Milked");
    GROUP(0, 0, 0.6f + 0.4f * w, x, wy, a * cv_01((o + 4) / 6));
    title_center(x + 1, wy + 2, RGBA(20, 6, 14, 150), 30, s);
    title_center(x, wy, MILK, 30, s);
  }
  return 1;
}

// The full view's button: the heart, fuller each time, its name and how many. given: when it was given one, 0: not lately
#define TOP_BTN_Y 11 // (the full views' top row: everything in it is this high)
#define TOP_BTN_H 42
#define MILK_BTN_W 100
#define MILK_BTN_H TOP_BTN_H
static void milk_button(float x, float y, int n, int down, unsigned given, int a) {
  const float t = given ? run(given, 56) * 56 : 56, w = MILK_BTN_W, h = MILK_BTN_H, cx = x + 25, cy = y + h / 2 - 1, px = 36, u = px / 24;
  const float rest = n ? 0.56f + 0.03f * fminf(12, n) : 0.3f, was = n > 1 ? 0.56f + 0.03f * fminf(12, n - 1) : 0.3f;
  const float level = t >= 56 ? rest : cv_mix(cv_mix(was, 1.12f, cv_out2(cv_part(t, 0, 9))), rest, cv_soft(cv_part(t, 24, 54))), given_ = t < 56 ? 1 - cv_soft(cv_part(t, 20, 56)) : 0;
  const float j = t < 56 ? (t < 4 ? -0.16f * cv_out2(t / 4) : 0.18f * expf(-(t - 4) / 8) * cosf((t - 4) * 0.4f + 2.3f)) : 0; // (squeezed, then it springs)
  const float on = follow_from(key_of(20, 2, 1), n != 0, n != 0, 0.3f);
  GROUP(0, 0, sink(key_of(19, 2, 1), down) * (1 + 0.06f * cv_bump(cv_part(t, 3, 20)) * (t < 56)), x + w / 2, y + h / 2, 1);
  SOFT(t < 56);
  if (given_ > 0) glow_box(x, y, w, h, h / 2, 14, with_alpha(ACC, (int)(150 * given_ * a / 255)));
  rrect_round(x, y + 3, w, h, h / 2, RGBA(0, 0, 0, a * 2 / 5));
  rrect_round(x, y, w, h, h / 2, with_alpha(mix_col(TEXT, ACC, on), a / 4));
  rrect_round(x + 1, y + 1, w - 2, h - 2, h / 2 - 1, with_alpha(mix_col(mix_col(SURF2, ACC, 0.16f + 0.16f * on), ACC, 0.45f * given_), a * 240 / 255));
  sheen(x + 1, y + 1, w - 2, h - 2, h / 2 - 1, 0, 0.6f, a / 6);
  const unsigned milk = with_alpha(MILK, a), glass = with_alpha(mix_col(ACC, RGBA(255, 255, 255, 255), n ? 0.22f : 0.5f), a);
  const float again = t < 56 ? cv_soft(cv_part(t, 7, 22)) : n > 0; // (what's run over runs over anew)
  milk_heart(cx, cy, px, 1 - j, 1 + j, level, 0.55f + 0.25f * wave(0.05f, 0) + (t < 56 ? 1.5f * expf(-t / 15) : 0), t < 56 ? (56 - t) * -0.28f : wave(0.035f, 0) * 2, again, glass, milk);
  live(); // (it sways, and lets a drop go now and then)
  { const float q = fmodf(now_at() * (t < 56 ? 0.045f : 0.014f), 1), d = q;
    if (again > 0.95f && n && d < 0.8f) milk_drop(cx + (MILK_RUN - MILK_MID) * u, cy + 9.2f * u + 9 * cv_in2(cv_part(d, 0.3f, 0.8f)), px * 0.24f * cv_01(d / 0.3f), 0, 1, with_alpha(MILK, (int)(a * (1 - cv_part(d, 0.6f, 0.8f))))); }
  if (t < 56) {
    for (int k = 0; k < 9; k++) { // (small ones out of its top)
      const float d = t - 8 - k % 2, q = d / (22 + k * 3 % 7);
      if (d <= 0 || q >= 1) continue;
      const float an = (k - 4) * 0.27f, v = 2.5f + 0.35f * (k * 5 % 4), vx = sinf(an) * v, vy = -cosf(an) * v + 0.24f * d;
      milk_drop(cx + (k - 4) * 1.6f + vx * d, cy - 11 - cosf(an) * v * d + 0.12f * d * d, (10 + k * 3 % 5) * (1 - 0.3f * q), vx, vy, with_alpha(MILK, (int)(a * (1 - cv_in3(q)))));
    }
  }
  char nb[12];
  if (n > 9999) snprintf(nb, sizeof nb, "%d k", n / 1000); else snprintf(nb, sizeof nb, "%d", n);
  text(x + 49, y + 17, with_alpha(TEXT, a * 2 / 3), 11, "Milked");
  GROUP(0, 0, 1 + 0.28f * cv_bump(cv_part(t, 8, 26)) * (t < 56), x + 49, y + 34, 1);
  roll_text(key_of(20, 3, 1), x + 49, y + 35, with_alpha(mix_col(TEXT, MILK, given_), a), 17, nb, 0);
}
