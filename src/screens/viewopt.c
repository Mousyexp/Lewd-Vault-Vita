// How a picture or a video sits in the full views (the Library's and the Browser's): its size (fit
// to the screen, fill it, its own pixels, the screen's width; a video can also be stretched) and the
// way round the Vita is held (portrait: the picture turned a quarter, as the comic reader turns
// pages). Settings (Viewing) and the full views' own panel (↑ on a picture, or the size button at
// the top) change them. Part of main.c (included before the viewers).

enum { VF_FIT, VF_FILL, VF_ORIG, VF_WIDTH, VF_STRETCH };
static const char *const VF_NAME[] = {"Fit to screen", "Fill the screen", "Original size", "Fit width", "Stretch to fill"};
static const char *const VF_SHORT[] = {"Fit", "Fill", "Original", "Width", "Stretch"};
enum { VOR_LAND, VOR_AUTO, VOR_PORT };
static const char *const VOR_SHORT[] = {"Landscape", "Auto", "Portrait"};
static const char *const VOR_NAME[] = {"Landscape", "Auto (tall ones upright)", "Portrait (all upright)"};
enum { VO_IFIT, VO_VFIT, VO_ORIENT, VO_N };
// (each row's icon a little picture of its choice: how the frame sits, or which way round)
static const char *const VF_ICON[] = {"vf_fit", "vf_fill", "vf_orig", "vf_width", "vf_stretch"};
static int *vo_val(int k) {
  return k == VO_IFIT ? &cfg.ifit : k == VO_VFIT ? &cfg.vfit : &cfg.iorient; // (the way round is one choice for both: vorient follows it)
}
static int vo_count(int k) { return k == VO_IFIT ? 4 : k == VO_VFIT ? 5 : 3; }
static const char *vo_icon(int k) {
  int v = *vo_val(k);
  if (k == VO_ORIENT) return v == VOR_AUTO ? "rotate" : v ? "vo_port" : "vo_land";
  return VF_ICON[v >= 0 && v < 5 ? v : 0];
}
static const char *vo_text(int k) { int v = *vo_val(k); return k == VO_ORIENT ? VOR_NAME[v] : VF_NAME[v]; }

// (what the full view shows now: a video's frame or a picture)
static int view_mode(int video) { return video ? cfg.vfit : cfg.ifit; }
static int view_tall; // (the picture shown is taller than wide: the full views set it before asking)
// (Auto: a tall picture or video turned a quarter so it runs along the screen's length and is shown bigger, the Vita
//  held on its side; a wide one stays as it is, it already fills the screen. Portrait: all of them, for a Vita that
//  stays on its side)
static int view_turned(int video, int tall) { const int o = video ? cfg.vorient : cfg.iorient; return o == VOR_PORT || (o == VOR_AUTO && tall); }
// (a page several screens long isn't a tall picture: it's read down the screen's whole width, not turned)
static int view_long(int video, float w, float h) { return !video && cfg.iorient != VOR_PORT && cfg.ifit == VF_FIT && h > w * 3.2f; }
static int view_portrait(int video) { return view_turned(video, view_tall); }

// The scale for a texture tw x th whose own pixels are ow x oh (0: not known), into a space aw x ah
// (the view's own: across and down as it's held).
static void view_fit(int mode, float tw, float th, float ow, float oh, float aw, float ah, float *sx, float *sy) {
  float fit = fminf(aw / tw, ah / th), s = fit;
  switch (mode) {
    case VF_FILL: s = fmaxf(aw / tw, ah / th); break;
    case VF_ORIG: s = ow > 0 && oh > 0 ? ow / tw : fit; break; // (each of its own pixels a screen pixel)
    case VF_WIDTH: s = aw / tw; break;
    case VF_STRETCH: *sx = aw / tw; *sy = ah / th; return;
  }
  *sx = *sy = s;
}
// A video's preview is at times another shape than the video: an upright one's as wide as the screen, itself blurred at
// its sides. It's cut to the video's shape, never shown so, nor squeezed into it. tw x th: the preview's size, and that
// of what's left of it; 1 when it's cut
static int view_cut(int video, float *tw, float *th, float iw, float ih) {
  if (!video || iw < 1 || ih < 1 || *tw < 1 || *th < 1) return 0;
  const float a = iw / ih, b = *tw / *th;
  if (b < a * 1.05f && b > a * 0.95f) return 0;
  if (b > a) *tw = *th * a; else *th = *tw / a;
  return 1;
}
// The size a picture of iw x ih of its own pixels (0: not known) is made at: as big as it's shown, so each of
// its pixels is one of the screen's. (It's never made bigger than it is.)
static void view_box(int video, int iw, int ih, int *w, int *h) {
  int por = view_turned(video, ih > iw * 1.15f), mode = view_mode(video);
  float aw = por ? H : W, ah = por ? W : H;
  *w = (int)aw; *h = (int)ah;
  if (iw < 1 || ih < 1) return;
  float s = mode == VF_WIDTH ? aw / iw : mode == VF_FILL ? fmaxf(aw / iw, ah / ih) : mode == VF_ORIG ? fminf(1, 1920.0f / (iw > ih ? iw : ih)) : 0;
  if (s > 0) { *w = (int)fminf(4096, iw * s + 0.5f); *h = (int)fminf(4096, ih * s + 0.5f); }
}
// ... and a picture of the vault, on the screen it's for
static void big_box(int item, int *w, int *h) {
  *w = W; *h = H;
  if (item < 0 || item >= vault.n) return;
  const LvItem *it = &vault.items[item];
  if (screen == S_CLEAN) { *w = CL_PW; *h = CL_PH; }
  else if (!slideshow && is_comic(item)) rd_box(rd_how(0), it->width > 0 ? (float)it->height / it->width : 0, w, h);
  else {
    view_box(is_video(it), it->width, it->height, w, h);
    if (is_tall(it) && cfg.ifit == VF_FIT && (*w == W || view_long(0, it->width, it->height))) { *w = W; *h = 4096; } // (a tall page: the screen's width, scrolled down)
  }
}
// The one at hand (t), or a copy made at exactly the size it's about to be drawn at (dw x dh)
static vita2d_texture *big_exact(vita2d_texture *t, float dw, float dh) {
  int k = shown[vk], w, h;
  if (!t || t != big_tex || big_item != k) return t;
  float tw = vita2d_texture_get_width(t);
  if (big_pref_item < 0 && fine_due(&vfine, k + 1, tw, dw, dh, vault.items[k].width, &w, &h)) { make_room((size_t)w * h * 4); ask_fine(&vfine, k, w, h); }
  vita2d_texture *f = fine_tex(&vfine, k + 1, tw, dw);
  return f ? f : t;
}
// Draws t (tw x th of it shown: a video's frame can be a bigger texture) at its scale, its centre
// moved by (ox, oy) in the view's space; in portrait the view's across is the screen's down (turned
// clockwise, as the comic reader does it).
static void view_draw(vita2d_texture *t, int por, float tw, float th, float ox, float oy, float sx, float sy, float area_h, unsigned tint) {
  if (!por) { vita2d_draw_texture_tint_part_scale(t, (W - tw * sx) / 2 + ox, (area_h - th * sy) / 2 + oy, 0, 0, tw, th, sx, sy, tint); return; }
  // (rotated around the cropped (0..tw, 0..th) sub-rectangle's center)
  float cx = W / 2.0f - oy, cy = area_h / 2.0f + ox;
  if (sx == 1 && sy == 1) { cx = on_px(cx, th); cy = on_px(cy, tw); }
  vita2d_draw_texture_part_tint_scale_rotate(t, cx, cy, 0, 0, tw, th, sx, sy, 1.5707963f, tint);
}
// A video's picture t, drawn as view_draw does (por), or with its corner at (x, y); and what else is on this screen: made up
// between it and the next one (media/tween.h: each of the two, with every corner of a grid moved along its way), or the
// other one, mixed into it
static int film_mesh(vita2d_texture *t, const LvTween *w, float at, int second, int por, float tw, float th, float x, float y, float sx, float sy, float area_h, unsigned tint) {
  static LvTweenPoint p[LV_TW_POINTS];
  vita2d_texture_vertex *v = vita2d_pool_memalign((size_t)lv_tween_points(w) * sizeof *v, 16);
  if (!v) return 0;
  const int n = lv_tween_mesh(w, tw, th, at, second, p);
  const float iw = 1.0f / vita2d_texture_get_width(t), ih = 1.0f / vita2d_texture_get_height(t);
  float cx = W / 2.0f - y, cy = area_h / 2.0f + x; // (as view_draw's)
  if (sx == 1 && sy == 1) { cx = on_px(cx, th); cy = on_px(cy, tw); }
  for (int k = 0; k < n; k++) {
    const float px = p[k].x * sx, py = p[k].y * sy;
    v[k] = (vita2d_texture_vertex){por ? cx + th * sy / 2 - py : x + px, por ? cy - tw * sx / 2 + px : y + py, 0.5f, p[k].u * iw, p[k].v * ih};
  }
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, (size_t)n, tint);
  return 1;
}
static void view_film(LvVideo *v, vita2d_texture *t, int por, float tw, float th, float x, float y, float sx, float sy, float area_h) {
  double much;
  vita2d_texture *m;
  const LvTween *w = lv_video_between(v, &much, &m);
  if (w && film_mesh(t, w, (float)much, 0, por, tw, th, x, y, sx, sy, area_h, 0xFFFFFFFFu)) {
    film_mesh(m, w, (float)much, 1, por, tw, th, x, y, sx, sy, area_h, RGBA(255, 255, 255, (int)(255 * much + 0.5)));
    return;
  }
  if (por) view_draw(t, 1, tw, th, x, y, sx, sy, area_h, 0xFFFFFFFFu);
  else vita2d_draw_texture_tint_part_scale(t, x, y, 0, 0, tw, th, sx, sy, 0xFFFFFFFFu);
  if (!(m = lv_video_mix(v, &much))) return;
  const unsigned tint = RGBA(255, 255, 255, (int)(255 * much + 0.5));
  if (por) view_draw(m, 1, tw, th, x, y, sx, sy, area_h, tint);
  else vita2d_draw_texture_tint_part_scale(m, x, y, 0, 0, tw, th, sx, sy, tint);
}
// A drag, a stick or a tap turned into the view's space
static float view_dx(int por, float dx, float dy) { return por ? dy : dx; }
static float view_dy(int por, float dx, float dy) { return por ? -dx : dy; }

// ----- the panel -----
// (its rows are what goes for the one shown: over a video a video's size, over a picture a picture's; in
//  Settings both, and the way round has a row of its own there. All of them were always there, and two alike in the
//  player looked like the same one twice)
static int vo_open, vo_sel, vo_rows[VO_N], vo_nrows; // (vo_sel: which of vo_rows)
static void view_options_open(int video) {
  const int all = screen == S_SETTINGS;
  vo_nrows = 0;
  if (all || !video) vo_rows[vo_nrows++] = VO_IFIT;
  if (all || video) vo_rows[vo_nrows++] = VO_VFIT;
  if (!all) vo_rows[vo_nrows++] = VO_ORIENT;
  vo_open = 1; vo_sel = 0; sfx(SFX_OPEN);
}
static const char *vo_name(int k) { return k == VO_ORIENT ? "Orientation" : screen != S_SETTINGS ? "Size" : k == VO_IFIT ? "Pictures: size" : "Videos: size"; }
static void draw_view_options(void) {
  const int w = 560, rh = 60, x = (W - w) / 2, h = vo_nrows * rh + 70, y = (H - h) / 2;
  WINDOW(90, GO_BACK, x, y, w, h);
  if (screen == S_SETTINGS) popup_alone(110, win_up); else popup_dim(160, win_up);
  rrect(x, y, w, h, 22, SURF);
  icon("image", x + 30, y + 30, ACC);
  title(x + 50, y + 38, TEXT, 22, "Viewing");
  text(x + w - 24 - text_w(13, "↔ change  ·  ○ done"), y + 36, FAINT, 13, "↔ change  ·  ○ done");
  int d = 0;
  static unsigned set_at; static int set_k, set_d; // (a choice changed: its new name comes in from the side it was turned to)
  { // (the chosen row's light, gliding from one to the other)
    const float ly = y + 58 + follow_from(key_of(18, 1, 1), vo_sel, vo_sel, 0.42f) * rh;
    SOFT(1);
    rrect(x + 10, ly, w - 20, rh - 6, 14, SURF2);
  }
  for (int k = 0; k < vo_nrows; k++) {
    int ry = y + 58 + k * rh, on = k == vo_sel;
    int cy = ry + (rh - 6) / 2;
    const float lit = follow_from(key_of(18, 2, k), 0, on, 0.3f), in_ = win_item(k), ch = k == set_k ? run(set_at, 16) : 1;
    GROUP(0, 16 * (1 - in_), 1, 0, 0, in_);
    rrect(x + 22, cy - 16, 32, 32, 10, mix_col4(with_alpha(ACC, 45), ACC, lit));
    icon_pop(vo_icon(vo_rows[k]), x + 38, cy, ch < 1 ? pop_sc_at(set_at) : 1, mix_col(ACC, RGBA(20, 12, 16, 255), lit));
    text(x + 68, cy + 6, TEXT, 17, vo_name(vo_rows[k]));
    const char *v = vo_text(vo_rows[k]);
    { GROUP(set_d * 22 * (1 - cv_out3(ch)), 0, 1, 0, 0, cv_out2(ch)); text(x + w - 54 - text_w(16, v), cy + 6, ACC, 16, v); }
    { GROUP(set_d > 0 ? 5 * cv_bump(ch) : 0, 0, 1, 0, 0, 1); text(x + w - 40, cy + 7, on ? ACC : FAINT, 20, "›"); }
    if (on) focus_ring_box(x + 10, ry, w - 20, rh - 6, 14);
    if (hit(x, ry, w, rh)) { vo_sel = k; d = in.tap_x < x + w / 2 ? -1 : 1; }
  }
  win_done(22);
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_DOWN) vo_sel = (vo_sel + 1) % vo_nrows;
  if (in.pressed & SCE_CTRL_UP) vo_sel = (vo_sel + vo_nrows - 1) % vo_nrows;
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) d = 1;
  if (in.pressed & SCE_CTRL_LEFT) d = -1;
  if (d) {
    int *v = vo_val(vo_rows[vo_sel]), n = vo_count(vo_rows[vo_sel]); *v = (*v + d + n) % n; sfx(SFX_TOGGLE);
    set_at = now_at(); set_k = vo_sel; set_d = d;
    if (vo_rows[vo_sel] == VO_ORIENT) cfg.vorient = cfg.iorient;
    cfg_save();
  }
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && (in.tap_x < x || in.tap_x > x + w || in.tap_y < y || in.tap_y > y + h))) { sfx(SFX_CLOSE); vo_open = 0; }
  in.pressed = 0; in.tap = 0; in.touching = 0; in.dbl = 0; in.flicked = 0;
}
// the top bar's button: a badge with the size's name, its right edge at rx
// (as big as ♥ Favorite, glass lit with the accent: easy to see and to hit)
static void view_btn_rect(int video, int rx, int *bx, int *bw) { *bw = text_w(16, VF_SHORT[view_mode(video)]) + 50; *bx = rx - *bw; }
static void view_btn_draw(int video, int a, int rx) {
  int bx, bw;
  view_btn_rect(video, rx, &bx, &bw);
  int pressed = in.touching && !in.moved && in.down_y < 64 && in.down_x >= bx && in.down_x < bx + bw;
  GROUP(0, 0, sink(key_of(19, 1, 1), pressed), bx + bw / 2.0f, 31, 1);
  rrect(bx, 12, bw, 38, 19, with_alpha(TEXT, a / 8));                                        // (its rim)
  rrect(bx + 1, 13, bw - 2, 36, 18, with_alpha(mix_col(SURF2, ACC, 0.38f), a * 235 / 255)); // (the glass, the accent in it)
  sheen(bx + 1, 13, bw - 2, 36, 18, 1, 0.6f, a / 7);                                        // (light along its top)
  int vm = view_mode(video);
  icon_sc(view_portrait(video) ? "vo_port" : VF_ICON[vm >= 0 && vm < 5 ? vm : 0], bx + 21, 31, 1.1f, with_alpha(TEXT, a));
  text(bx + 38, 37, with_alpha(TEXT, a), 16, VF_SHORT[view_mode(video)]);
}
static int view_btn_hit(int video, int rx) {
  int bx, bw;
  view_btn_rect(video, rx, &bx, &bw);
  return in.tap && in.tap_y < 64 && in.tap_x >= bx - 6 && in.tap_x < bx + bw + 6;
}

// One finger's drag in a full view: moves a picture bigger than the screen (zoomed in, or by its
// size: past its edge sideways, a swipe to the next), and in portrait a swipe along the view.
// Returns 0 when it's neither, for the view's own gestures.
static int view_drag(int por, float zoom, float mx, float my, float *pan_x, float *pan_y, float *swipe) {
  float vdx = view_dx(por, in.drag_dx, in.drag_dy), vdy = view_dy(por, in.drag_dx, in.drag_dy);
  float mvx = view_dx(por, in.tx - in.down_x, in.ty - in.down_y), mvy = view_dy(por, in.tx - in.down_x, in.ty - in.down_y);
  int across = fabsf(mvx) > fabsf(mvy);
  if (zoom > 1.01f) { *pan_x += vdx; *pan_y += vdy; return 1; }
  if (mx > 1 || my > 1) {
    int at_edge = mx <= 1 || (vdx > 0 && *pan_x >= mx - 0.5f) || (vdx < 0 && *pan_x <= -mx + 0.5f);
    if (across && (fabsf(*swipe) > 0.5f || at_edge)) *swipe += vdx;
    else { *pan_x += vdx; *pan_y += vdy; }
    return 1;
  }
  if (por) { if (across) *swipe += vdx; return 1; } // (portrait: no swipe down to close, no pull-up)
  return 0;
}
// where a tap is in the view's space (its centre's offset, for zooming in on it)
static void view_tap_off(int por, float aw, float ah, float *ox, float *oy) {
  float tx = por ? in.tap_y : in.tap_x, ty = por ? W - in.tap_x : in.tap_y;
  *ox = aw / 2 - tx; *oy = ah / 2 - ty;
}

// Two fingers in a full view: zoom towards the point between them (the picture under the fingers
// stays under them) and move with them. d0 0: the pinch just began. pan is the picture's centre
// moved from the view's, in the view's space; zoom 1 fits.
static void view_pinch(int por, float aw, float ah, float *zoom, float *pan_x, float *pan_y, float *d0, float *z0, float *pmx, float *pmy) {
  float d = hypotf(in.t2x - in.tx, in.t2y - in.ty);
  float sx = (in.tx + in.t2x) / 2.0f, sy = (in.ty + in.t2y) / 2.0f;
  float vx = por ? sy : sx, vy = por ? W - sx : sy; // (the midpoint in the view's space)
  float mx = vx - aw / 2, my = vy - ah / 2;
  if (*d0 <= 0 || d < 1) { *d0 = d > 1 ? d : 1; *z0 = *zoom; *pmx = mx; *pmy = my; return; }
  float zold = *zoom, znew = *z0 * d / *d0;
  if (znew < 1) znew = 1 - (1 - znew) * 0.55f; // (smaller than it fits: it gives a little, and springs back)
  znew = fminf(6, fmaxf(0.55f, znew));
  // (what was under the fingers last frame: kept under them now, at the new size)
  float cx = (*pmx - *pan_x) / zold, cy = (*pmy - *pan_y) / zold;
  *pan_x = mx - cx * znew;
  *pan_y = my - cy * znew;
  *zoom = znew;
  *pmx = mx; *pmy = my;
  if (znew <= 1.001f) { *pan_x = 0; *pan_y = 0; }
}

// ----- the fingers on a full view (the Library's and the Browser's do the same) -----
// Across: to the next one. Down: the picture comes along, and let go far enough, goes home to its card. Up: the
// details. Two: zoom. Zoomed in, or bigger than the screen: it's moved about, and flung.
typedef struct {
  FullMove *m; Flight *f;
  float *zoom, *pan_x, *pan_y, *tall_v; // (tall_v: a tall page flung; NULL: there are none)
  int *details; Spring *det;            // (its details: whether they're to be up, and how far they are)
  int paging;                           // (the finger that's down goes from one to the next)
  float pull0;                          // (it pulls the details, up or back down: how far up they'd be with it where it went down; below 0: it doesn't)
  float d0, z0, pmx, pmy;               // (a pinch)
  unsigned caught;                      // (which finger this is about)
  unsigned spent;                       // (this one's done with: it was down as a button went on to the next)
} Touches;
static void touch_spent(Touches *t) { t->spent = in.touching ? in.down_frame : 0; t->paging = 0; t->pull0 = -1; t->d0 = 0; }
typedef struct { int por, tall, many, flies, rises; float aw, ah, mx, my; } ViewNow; // (many: there are others beside it, below 0: an episode, which isn't swiped past at all; flies: it can go home; rises: it has details)
enum { T_NONE, T_NEXT, T_PREV, T_HOME };
// (a frame of them; *vel: how fast it was going, let go, the way the pages lie)
static int view_touch(Touches *t, const ViewNow *v, float *vel) {
  FullMove *m = t->m;
  *vel = 0;
  if (in.touching && t->spent && in.down_frame == t->spent) return T_NONE;
  if (in.touching) {
    const float dx = in.tx - in.down_x, dy = in.ty - in.down_y, up = t->det->x;
    if (in.down_frame != t->caught) { t->caught = in.down_frame; t->paging = fabsf(m->go.x) > 3; t->pull0 = -1; } // (put on it while it's going: held there)
    if (t->pull0 < 0 && up > 0.5f) {
      if (!(in.down_y > H - up * 300 && dy > 14)) return T_NONE;
      t->pull0 = up + 14 / 300.0f;
    }
    if (t->pull0 >= 0) { const float to = t->pull0 - dy / 300; *t->det = (Spring){to > 1 ? 1 + (to - 1) * 0.15f : fmaxf(0, to), 0}; live(); return T_NONE; }
    if (in.tcount >= 2) { t->paging = 0; view_pinch(v->por, v->aw, v->ah, t->zoom, t->pan_x, t->pan_y, &t->d0, &t->z0, &t->pmx, &t->pmy); return T_NONE; }
    t->d0 = 0;
    if (in.multi && *t->zoom <= 1.01f) return T_NONE; // (the pinch's last finger: nothing till it lifts)
    const int across = fabsf(dx) > fabsf(dy);
    float to = m->go.x;
    if (*t->zoom > 1.01f && !t->paging) { *t->pan_x += view_dx(v->por, in.drag_dx, in.drag_dy); *t->pan_y += view_dy(v->por, in.drag_dx, in.drag_dy); }
    else if (v->tall && !t->paging && !across) { *t->pan_y += in.drag_dy; *t->tall_v = 0; }
    else if (!v->tall && !t->f->pulled && view_drag(v->por, *t->zoom, v->mx, v->my, t->pan_x, t->pan_y, &to)) {}
    else if (fly_pull(t->f, v->flies && !t->paging && up < 0.05f && m->go.x == 0, t->f->id)) {}
    else if (t->paging || across) to += view_dx(v->por, in.drag_dx, in.drag_dy);
    else if (dy < -24 && v->rises) { t->pull0 = 0; in.down_y = in.ty; *t->details = 1; } // (up: the details come with it)
    if (to != m->go.x && v->many >= 0) { m->go = (Spring){m->go.x + (to - m->go.x) * (v->many ? 1 : 0.35f), 0}; t->paging = 1; live(); }
    return T_NONE;
  }
  t->d0 = 0;
  *vel = view_dx(v->por, in.fvx, in.fvy);
  if (t->pull0 >= 0) {
    *t->details = t->det->x > 0.5f ? in.fvy < 5 : in.fvy < -5;
    t->det->v = -in.fvy / 300;
    t->pull0 = -1;
    sfx(*t->details ? SFX_OPEN : SFX_CLOSE);
  }
  if (fly_let_go(t->f)) return T_HOME;
  if (in.flicked && v->tall && *t->zoom < 1.01f && !t->paging && fabsf(in.fvy) > fabsf(in.fvx)) *t->tall_v = in.fvy * 1.4f;
  else if (in.flicked && !t->paging && !in.multi && (*t->zoom > 1.01f || v->mx > 1 || v->my > 1)) { m->vx = *vel; m->vy = view_dy(v->por, in.fvx, in.fvy); } // (flung: it glides on a little)
  if (t->paging) {
    t->paging = 0;
    const int dir = v->many > 0 ? page_let_go(m, *vel) : 0;
    if (dir) return dir > 0 ? T_NEXT : T_PREV;
    m->go.v = *vel;
  }
  if (*t->zoom < 0.74f && v->flies) return T_HOME; // (pinched right down: back to its card)
  if (*t->zoom < 1 && !m->zooming) zoom_go(m, *t->zoom, *t->pan_x, *t->pan_y, 1, 0, 0);
  else if (*t->zoom < 1.01f && !m->zooming) *t->zoom = 1;
  return T_NONE;
}
// One beside the one shown (t; NULL: it's not here yet), its own pixels iw x ih (0: not known): as it'll lie once it's
// here, `off` along from there. tall: a tall page of it is the screen's width, from its top
static void view_aside(vita2d_texture *t, int video, int iw, int ih, int tall, float off, int por) {
  if (fabsf(off) >= (por ? H : W)) return;
  GROUP(por ? 0 : off, por ? off : 0, 1, 0, 0, 1);
  if (!t || vita2d_texture_get_width(t) < 1 || vita2d_texture_get_height(t) < 1) { spinner(W / 2, H / 2, 20); return; }
  scr_stamp(t);
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  const float fw = tw, fh = th;
  const int turned = view_turned(video, iw > 0 && ih > 0 ? ih > iw * 1.15f : th > tw * 1.15f) && !(tall && view_long(video, iw, ih));
  float sx, sy, oy = 0;
  const int cut = view_cut(video, &tw, &th, iw, ih);
  view_fit(view_mode(video), tw, th, iw, ih, turned ? H : W, turned ? W : H, &sx, &sy);
  if (cut) { draw_place(t, fw, fh, &(Place){(W - tw * sx) / 2, (H - th * sy) / 2, tw * sx, th * sy, turned, 1}, 1, 0xFFFFFFFFu); return; }
  if (tall && !turned && view_mode(video) == VF_FIT && th > tw * 2.2f) { sx = sy = W / tw; oy = (th * sy - H) / 2; }
  if (own_size(tw, th, tw * sx, th * sy)) sx = sy = 1;
  view_draw(t, turned, tw, th, 0, oy, sx, sy, H, 0xFFFFFFFFu);
}
