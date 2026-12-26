// A picture between its card and the full view, and what moves in the full views: from one picture to the next, a
// zoom going somewhere by itself.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- from a card to the full view, and back ----------
// The page the card is on is drawn as ever, under the picture, while it grows out of its card, while a finger pulls it
// down, and while it goes home. The card's own place is empty meanwhile, so it's one picture that goes from one to the
// other; and once it's on its way home the page is there to be used already.
enum { FLY_NONE, FLY_OUT, FLY_HELD, FLY_HOME };
typedef struct { float x, y, w, h, turn, q; } Place; // (a picture's box, about its middle; how far it's turned, 0 to 1 a quarter; how much wider than its own shape it's drawn)
typedef struct {
  int phase; uintptr_t id;       // (id: whose card it is, item_key or the like)
  unsigned at, seen;             // (when this phase began; when its card was last there)
  Rect card;                     // (its card, where the page has it)
  int pulled;                    // (by the finger that's down now)
  Spring u, px, py;              // (on its way out or home, 0 to 1; how far the finger has pulled it)
  float x0, y0, dim;             // (where that finger began to; how dark the page behind was when it was let go)
  Place was, now;                // (where it was drawn last; on its way home, where it's now)
  vita2d_texture *tex; LvVideo *vid; // (home: its picture, its own now that the full view has let go of it)
  int ghost; float veil;         // (home from a comic: other pages were on the screen beside it, which thins away as it was; how dim it was read, 0 to 1)
} Flight;
static Flight lfly, wfly; // (the Library's, the Browser's)
static int page_behind;   // (a page is being drawn under a full view: it answers nothing, and starts nothing)
static void video_close_later(LvVideo *v); // (viewer.c)

// (something's own key, by its address: a favourite's, a book's; never 0)
static uintptr_t addr_key(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return h | 1;
}
static void fly_end(Flight *f) {
  if (f->vid) video_close_later(f->vid);
  if (f->tex) release_tex(f->tex);
  memset(f, 0, sizeof *f);
}
// (another video's about to be opened: there's one player at a time)
static void flights_let_go(void) { if (lfly.vid) fly_end(&lfly); if (wfly.vid) fly_end(&wfly); }
// Out of its card. The page changes in this frame
static void fly_out(Flight *f, uintptr_t id) {
  fly_end(f);
  f->phase = FLY_OUT; f->id = id; f->at = now_at();
}
// Where a box in the group being drawn lies on the screen
static Rect on_screen(float x, float y, float w, float h) { return (Rect){x * grp.sc + grp.x, y * grp.sc + grp.y, w * grp.sc, h * grp.sc}; }
// The page's own cards ask, each as it's drawn: 1 while its picture's away, and it's left out
static int fly_card(Flight *f, uintptr_t id, float x, float y, float w, float h) {
  if (!f->phase || f->id != id) return 0;
  f->card = on_screen(x, y, w, h);
  f->seen = drawn_no;
  return f->phase != FLY_HOME || frame_no - f->at < 16;
}
// How much of the page behind shows through: 0, it needn't be drawn
static float fly_behind(const Flight *f) {
  if (f->phase != FLY_OUT && f->phase != FLY_HELD) return 0;
  return fmaxf(1 - cv_01(f->u.x), fminf(0.85f, fabsf(f->py.x) / 300));
}
// A part of a picture, (u0, v0) to (u1, v1) of it, filling a box whose edges may lie between pixels; quarter: turned a
// quarter clockwise. The rows and columns the box covers only partly are drawn as strips of their own, as much as it covers
// of them. (In one piece, an edge steps from one pixel to the next while the picture itself glides, the left one at one
// moment and the right one at another: on one that drifts or grows slowly it's seen as a twitch)
static void draw_edged(vita2d_texture *t, Rect b, float u0, float v0, float u1, float v1, int quarter, unsigned tint) {
  const float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  const float x0 = grp.x + grp.sc * b.x, y0 = grp.y + grp.sc * b.y, w = b.w * grp.sc, h = b.h * grp.sc, x1 = x0 + w, y1 = y0 + h; // (as it lies on the screen)
  const float l = ceilf(x0 - 0.004f), r = floorf(x1 + 0.004f), o = ceilf(y0 - 0.004f), u = floorf(y1 + 0.004f); // (its whole pixels)
  for (int part = 0; part < 5; part++) { // (those, then the left, right, upper and lower strip)
    float x[2] = {l, r}, y[2] = {o, u}, much = 1;
    if (part == 1) { much = l - x0; x[0] = l - 1; x[1] = l; }
    if (part == 2) { much = x1 - r; x[0] = r; x[1] = r + 1; }
    if (part == 3) { much = o - y0; y[0] = o - 1; y[1] = o; }
    if (part == 4) { much = y1 - u; y[0] = u; y[1] = u + 1; }
    if (much < 0.02f || x[1] <= x[0] || y[1] <= y[0]) continue;
    float fx[2] = {(x[0] - x0) / w, (x[1] - x0) / w}, fy[2] = {(y[0] - y0) / h, (y[1] - y0) / h}; // (where in the picture: a strip, its edge's own colours)
    if (part == 1 || part == 2) fx[0] = fx[1] = part == 1 ? much / 2 / w : 1 - much / 2 / w;
    if (part > 2) fy[0] = fy[1] = part == 3 ? much / 2 / h : 1 - much / 2 / h;
    vita2d_texture_vertex *m = vita2d_pool_memalign(4 * sizeof *m, 16);
    if (!m) return;
    for (int k = 0; k < 4; k++) {
      const float at = quarter ? fy[k >> 1] : fx[k & 1], down = quarter ? 1 - fx[k & 1] : fy[k >> 1];
      m[k] = (vita2d_texture_vertex){(x[k & 1] - grp.x) / grp.sc, (y[k >> 1] - grp.y) / grp.sc, 0.5f, (u0 + (u1 - u0) * at) / tw, (v0 + (v1 - v0) * down) / th};
    }
    vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, 4, with_alpha(tint, (int)((tint >> 24) * fminf(1, much) + 0.5f)));
  }
}
// A picture, tw x th of its texture, in its place: as much of it as fits the box's shape (cover: 1), or all of it (0)
static void draw_place(vita2d_texture *t, float tw, float th, const Place *p, float cover, unsigned tint) {
  DRAW_GUARD(tw, th, p->x, p->y, p->w, p->h, p->q, p->turn, cover);
  if (tw < 1 || th < 1 || p->w < 1 || p->h < 1 || p->q <= 0) return;
  const float vw = tw * p->q, sc = fminf(p->w / vw, p->h / th), sv = fmaxf(p->w / vw, p->h / th), s = sc + (sv - sc) * cover;
  const float pw = fminf(vw, p->w / s) / p->q, ph = fminf(th, p->h / s);
  if (p->turn == 0 || p->turn == 1) {
    const float w = pw * s * p->q, h = ph * s, bw = p->turn == 1 ? h : w, bh = p->turn == 1 ? w : h;
    draw_edged(t, (Rect){p->x + (p->w - bw) / 2, p->y + (p->h - bh) / 2, bw, bh}, (tw - pw) / 2, (th - ph) / 2, (tw + pw) / 2, (th + ph) / 2, p->turn == 1, tint);
    return;
  }
  vita2d_draw_texture_part_tint_scale_rotate(t, p->x + p->w / 2, p->y + p->h / 2, (tw - pw) / 2, (th - ph) / 2, pw, ph, s * p->q, s, p->turn * 1.5707963f, tint);
}
static Place place_mix(const Place *a, const Place *b, float u) {
  return (Place){cv_mix(a->x, b->x, u), cv_mix(a->y, b->y, u), cv_mix(a->w, b->w, u), cv_mix(a->h, b->h, u), cv_mix(a->turn, b->turn, u), cv_mix(a->q, b->q, u)};
}
// A frame of it on its way out, or held: its place in the full view in, where it is meanwhile out; how much of it is
// left out, as its card leaves it, is given back. (Call each frame the full view draws one; f->was is kept by it)
static float fly_place(Flight *f, Place *p) {
  float cover = 0;
  if (f->phase == FLY_OUT || f->phase == FLY_HELD) {
    const float u = spring(&f->u, 1, 0.27f, 0.92f, 0.0015f);
    if (u != 1) {
      const int has = drawn_no - f->seen <= 1;
      const Rect c = f->card;
      const Place a = has ? (Place){c.x, c.y, c.w, c.h, 0, 1} : (Place){p->x + p->w * 0.14f, p->y + p->h * 0.14f, p->w * 0.72f, p->h * 0.72f, p->turn, p->q};
      cover = has ? 1 - cv_01(u) : 0;
      *p = place_mix(&a, p, u);
    }
    if (!f->pulled) { spring(&f->px, 0, 0.3f, 0.8f, 0.2f); spring(&f->py, 0, 0.3f, 0.8f, 0.2f); }
    const float k = 1 - fminf(0.45f, fmaxf(0, f->py.x) / H * 0.7f), cx = p->x + p->w / 2 + f->px.x, cy = p->y + p->h / 2 + f->py.x;
    p->w *= k; p->h *= k; p->x = cx - p->w / 2; p->y = cy - p->h / 2;
    if (u == 1 && f->u.v == 0 && !f->pulled && f->px.x == 0 && f->py.x == 0) f->phase = FLY_NONE;
  }
  f->was = *p;
  return cover;
}
// A finger on the full view: 1 while it pulls the picture down (may: it can begin to now)
static int fly_pull(Flight *f, int may, uintptr_t id) {
  const float dx = in.tx - in.down_x, dy = in.ty - in.down_y;
  if (!f->pulled) {
    if (!may || !(dy > 22 && dy > fabsf(dx) * 1.3f)) return 0;
    if (!f->phase) { f->u = (Spring){1, 0}; f->px = f->py = (Spring){0, 0}; }
    f->phase = FLY_HELD; f->id = id; f->pulled = 1;
    f->x0 = dx - f->px.x / 0.7f; f->y0 = dy - f->py.x;
  }
  const float down = dy - f->y0;
  f->px = (Spring){(dx - f->x0) * 0.7f, 0};
  f->py = (Spring){down > 0 ? down : down * 0.3f, 0};
  live();
  return 1;
}
// (let go: 1 when it was far enough down, or flicked down, to go home; else it springs back)
static int fly_let_go(Flight *f) {
  if (!f->pulled) return 0;
  f->pulled = 0;
  if (f->py.x > 100 || (f->py.x > 16 && in.fvy > 8)) return 1;
  f->px.v = in.fvx * 0.7f; f->py.v = in.fvy;
  return 0;
}
// Home: from where it's drawn now. The full view closes in this frame, its picture handed over (vid, tex: its own;
// neither: the page finds it, by what the card is)
static void fly_home(Flight *f, uintptr_t id, vita2d_texture *tex, LvVideo *v) {
  const Place was = f->was;
  const float dim = 1 - fly_behind(f), dx = f->card.x + f->card.w / 2 - was.x - was.w / 2, dy = f->card.y + f->card.h / 2 - was.y - was.h / 2, far = dx * dx + dy * dy;
  const float vel = f->py.x > 0 && far > 100 && f->seen ? (in.fvx * dx + in.fvy * dy) / far : 0; // (the finger's, as far as it goes that way)
  memset(f, 0, sizeof *f);
  f->phase = FLY_HOME; f->id = id; f->at = now_at(); f->was = was; f->dim = dim;
  f->u.v = fminf(0.1f, fmaxf(0, vel));
  f->tex = tex; f->vid = v;
  if (v && !lv_video_paused(v)) lv_video_pause(v, 1); // (its sound stops as it goes)
}
// A frame of it on its way home, over its page: into its card, or, with none there, it sinks away
static void fly_home_draw(Flight *f, vita2d_texture *t, float tw, float th) {
  if (f->phase != FLY_HOME) return;
  const int has = f->seen != 0; // (seen since it set out)
  const float g = run(f->at, has ? 22 : 15);
  if (f->dim > 0) vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(255 * f->dim * (1 - cv_out2(run(f->at, 13))))));
  if (f->vid) { vita2d_texture *vt = lv_video_frame(f->vid); if (vt) { t = vt; tw = lv_video_width(f->vid); th = lv_video_height(f->vid); } }
  else if (f->tex) { t = f->tex; tw = vita2d_texture_get_width(t); th = vita2d_texture_get_height(t); }
  if (g >= 1 || !t) { fly_end(f); return; }
  if (f->ghost && turn.kind == TURN_OWN && turn.old && g < 0.5f) { vita2d_draw_texture_tint(turn.old, 0, 0, RGBA(255, 255, 255, (int)(255 * (1 - cv_out2(g * 2))))); grab_drawn(turn.old); }
  if (!has) {
    GROUP(0, 26 * cv_in2(g), 1 - 0.14f * cv_out2(g), f->was.x + f->was.w / 2, f->was.y + f->was.h / 2, 1 - cv_out2(g));
    draw_place(t, tw, th, &f->was, 0, 0xFFFFFFFFu);
    return;
  }
  const float u = spring(&f->u, 1, 0.36f, 1, 0.001f), a = 1 - cv_soft(cv_part(g, 0.72f, 1));
  const Place c = {f->card.x, f->card.y, f->card.w, f->card.h, 0, 1}, p = f->now = place_mix(&f->was, &c, u);
  const int lit = (int)(255 * (1 - f->veil * (1 - cv_01(u))));
  SOFT(1);
  if (p.turn < 0.02f) glow_box(p.x, p.y + 4, p.w, p.h, 6, 20, RGBA(0, 0, 0, (int)(120 * a * (1 - cv_01(u)))));
  draw_place(t, tw, th, &p, cv_01(u), RGBA(lit, lit, lit, (int)(255 * a)));
}

// ---------- from one picture to the next ----------
// They lie side by side, a little apart, and go with the finger; a button sends them along the same way. A fast one
// after the other catches up: the further off, the faster.
#define PAGE_GAP 24
typedef struct {
  Spring go;               // (how far the one shown is off its place, along)
  int from, dir;           // (the one it came from, + 1, lying beside it on that side: 1, before it; -1, after it)
  vita2d_texture *scr; Rect scr_at; float scr_off; unsigned scr_of; // (that one was a video: the screen as it was, the part of it with its picture)
  unsigned gone_at;        // (that one's been deleted: it shrinks away where it was, as the next comes in)
  int zooming; Spring z; float z0, z1, x0, y0, x1, y1; // (a zoom going somewhere by itself)
  float vx, vy;            // (zoomed in and flung: how fast it goes, a frame)
  Spring turn;             // (lying across, 0, or lengthwise, 1)
  int whose, had; unsigned here_at; // (the one shown, + 1; what of it: 1 its small picture, 2 the real one; since when)
} FullMove;
static FullMove lmove, wmove;
static float page_span(int por) { return (por ? H : W) + PAGE_GAP; }
static void page_rest(FullMove *m) { m->go = (Spring){0, 0}; m->from = 0; m->scr = NULL; m->gone_at = 0; m->zooming = 0; m->vx = m->vy = 0; }
// (the finger's off: which way it goes on: 1 the next, -1 the one before, 0 back to its place. vel: along, a frame)
static int page_let_go(const FullMove *m, float vel) {
  const float x = m->go.x;
  if (x < -110 || (x < -18 && vel < -6)) return 1;
  if (x > 110 || (x > 18 && vel > 6)) return -1;
  return 0;
}
// (about to go on from a video: how its screen was, as nothing's left of it once its player has gone)
static void page_keep(FullMove *m, const Place *p) {
  const float x0 = fmaxf(0, p->x), y0 = fmaxf(0, p->y), x1 = fminf(W, p->x + p->w), y1 = fminf(H, p->y + p->h);
  m->scr = x1 > x0 && y1 > y0 ? grab_rows(0, H) : NULL;
  m->scr_at = (Rect){x0, y0, x1 - x0, y1 - y0};
  m->scr_off = m->go.x; m->scr_of = drawn_no;
}
// Another one's shown from now on, the next (dir 1) or the one before (-1): it comes in from that side
static void page_turned(FullMove *m, int dir, int from, int por, float vel) {
  const float span = page_span(por);
  m->go.x += dir * span;
  if (fabsf(m->go.x) > span * 1.7f) m->go.x = dir * span * 1.7f;
  if (vel != 0) m->go.v = vel;
  m->from = from + 1; m->dir = dir; m->zooming = 0; m->vx = m->vy = 0;
  if (m->scr_of != drawn_no) m->scr = NULL; // (the one it came from now is another)
  else m->scr_off += dir * span; // (where it's drawn: as far from its place as the new one is, less a page)
}
// The one shown was deleted, and another's in its place: that comes in from the side, and the old one, from where it
// was, shrinks away
static void page_gone(FullMove *m, const Place *was, int por) {
  page_rest(m);
  page_keep(m, was);
  m->gone_at = now_at();
  page_turned(m, 1, -1, por, 0);
}
// (a frame on; held: a finger has it)
static float page_run(FullMove *m, int held) {
  if (!held && (m->go.x != 0 || m->go.v != 0)) spring(&m->go, 0, 0.3f, 1, 0.3f);
  if (m->go.x == 0) { m->from = 0; m->scr = NULL; m->gone_at = 0; }
  return m->go.x;
}
// The screen of the video that was there, going (1: there was one)
static int page_screen(FullMove *m) {
  if (!m->scr) return m->gone_at != 0;
  const float by = m->gone_at ? 0 : m->go.x - m->scr_off, e = m->gone_at ? run(m->gone_at, 15) : 0;
  GROUP(0, 0, 1 - 0.4f * cv_out2(e), m->scr_at.x + m->scr_at.w / 2, m->scr_at.y + m->scr_at.h / 2, 1 - cv_out2(e));
  SOFT(1);
  vita2d_draw_texture_tint_part(m->scr, m->scr_at.x + (m->turn.x > 0.5f ? 0 : by), m->scr_at.y + (m->turn.x > 0.5f ? by : 0), m->scr_at.x, m->scr_at.y, m->scr_at.w, m->scr_at.h, 0xFFFFFFFFu);
  grab_drawn(m->scr);
  return 1;
}
// How much there is of the real picture (or a video's own), coming up over the small one shown until then: 0 to 1
static float page_here(FullMove *m, int whose, int real) {
  if (m->whose != whose + 1) { m->whose = whose + 1; m->had = real ? 2 : 1; m->here_at = 0; }
  if (real && m->had == 1) { m->had = 2; m->here_at = now_at(); }
  else if (!real) { m->had = 1; m->here_at = 0; }
  return real ? cv_soft(run(m->here_at, 12)) : 1;
}

// ---------- a zoom that goes by itself ----------
static void zoom_go(FullMove *m, float z, float x, float y, float to, float tx, float ty) {
  m->zooming = 1; m->z = (Spring){0, 0}; m->z0 = z; m->x0 = x; m->y0 = y; m->z1 = to; m->x1 = tx; m->y1 = ty; m->vx = m->vy = 0;
}
// (a frame of it; and of one flung while zoomed in. The point it's zoomed on stays where it is)
static void zoom_run(FullMove *m, float *z, float *x, float *y, int held) {
  if (held) { m->zooming = 0; m->vx = m->vy = 0; return; }
  if (m->zooming) {
    const float u = spring(&m->z, 1, 0.3f, 1, 0.001f);
    *z = u == 1 ? m->z1 : m->z0 * powf(m->z1 / m->z0, u);
    const float q = fabsf(m->z1 - m->z0) > 0.001f ? (*z - m->z0) / (m->z1 - m->z0) : u;
    *x = cv_mix(m->x0, m->x1, q); *y = cv_mix(m->y0, m->y1, q);
    if (u == 1) m->zooming = 0;
  } else if (m->vx != 0 || m->vy != 0) {
    *x += m->vx * ft; *y += m->vy * ft;
    m->vx *= decay(0.93f); m->vy *= decay(0.93f);
    if (hypotf(m->vx, m->vy) < 0.3f) m->vx = m->vy = 0;
    live();
  }
}
