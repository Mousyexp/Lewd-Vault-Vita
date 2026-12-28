// Clean up, as the phone's: one at a time, a video playing on its card; swipe it away (or ←) to let it go, keep it (→),
// undo (△); nothing is deleted until the end, when the ones let go go into the vault's _trash at once. What comes next is
// here before it's its turn: the pictures decoded, the videos' moving previews read (their files aren't touched).
// And the health check: what's wrong in the vault and what can be put right. Compiled inside main.c.

static int *cl_order, cl_n, cl_k;   // the items to look at (never opened first, then the least seen)
static unsigned char *cl_gone;      // per item: let go (of those there were as it was opened: one saved since isn't)
static int cl_of;                   // (how many those are)
static int cl_ngone, cl_kept;
static long long cl_freed;          // (how large those let go are, together)
static int cl_hist[64], cl_nhist;   // (for undo)
static signed char cl_hway[64];     // (and the way each went: 0 kept, 1 let go, 2 hearted)
static Spring cl_sx, cl_sy;         // (how far the card is from its place: under the finger, or on its way back)
static Spring cl_up;                // (how far the card has come up from under the one before it: 0 to 1)
static int cl_confirm;
// (the card on its way off the screen after a decision: since when, from where, how fast, which item; film: it's playing still)
static struct { unsigned at; float x, y, vx, vy; int item, film; } cl_fly = {.item = -1};
enum { CL_LET, CL_HEART, CL_KEEP, CL_UNDO, CL_DONE, CL_BTNS };
static unsigned cl_btn_at[CL_BTNS]; // (each button's last press)
static unsigned cl_at;              // (since when this card has been the one)
static float cl_seen;               // (how much of its film shows)
enum { CL_X = W / 2, CL_Y = 62 + CL_PH / 2, CL_FOOT = 474, CL_FLY = 22, CL_AHEAD = 10 }; // (AHEAD: the stills of so many more)

static float *cl_score;
static int cmp_clean(const void *a, const void *b) {
  float x = cl_score[*(const int *)a], y = cl_score[*(const int *)b];
  return x < y ? -1 : x > y;
}
static void clean_open(void) {
  free(cl_order); free(cl_gone); free(cl_score);
  cl_order = malloc((nshown + 1) * sizeof *cl_order);
  cl_gone = calloc(vault.n + 1, 1);
  cl_of = vault.n;
  cl_score = malloc((vault.n + 1) * sizeof *cl_score);
  cl_n = cl_k = cl_ngone = cl_kept = cl_nhist = cl_confirm = 0; cl_freed = 0;
  cl_sx = cl_sy = (Spring){0, 0}; cl_up = (Spring){0, 0}; cl_at = now_at(); cl_seen = 0;
  cl_fly.at = 0; cl_fly.item = -1; memset(cl_btn_at, 0, sizeof cl_btn_at);
  if (!cl_order || !cl_gone || !cl_score) { say("Not enough memory"); return; }
  // (from the Library as it's filtered now: the ones looked at least, and rated lowest, first)
  for (int k = 0; k < nshown; k++) {
    int i = shown[k];
    if (is_locked(i)) continue;
    const LvItem *it = &vault.items[i];
    cl_score[i] = lv_views_of(&vault, it) * 2.0f + lv_likes_of(&vault, it) * 6.0f + it->quality * 3.0f + (rnd() % 100) / 100.0f;
    cl_order[cl_n++] = i;
  }
  qsort(cl_order, cl_n, sizeof *cl_order, cmp_clean);
  screen = S_CLEAN;
  if (cl_n) ask_big(cl_order[0]);
}
static void cl_come(void) { cl_at = now_at(); cl_seen = 0; if (cl_k < cl_n) ask_big(cl_order[cl_k]); } // (another card is the one)
// gone: 1 let go, 0 keep, 2 keep and heart it (it sorts to Most loved)
static void clean_next(int gone) {
  int i = cl_order[cl_k];
  static const signed char DX[3] = {1, -1, 0}, DY[3] = {0, 0, -1};
  cl_fly.item = i; cl_fly.at = now_at(); cl_fly.film = cl_seen > 0.5f;
  if (!cl_fly.film) held_stop();
  cl_fly.x = cl_sx.x; cl_fly.y = fminf(0, cl_sy.x); // (from where the finger left it, at its speed or faster)
  cl_fly.vx = DX[gone] * fmaxf(26, fabsf(cl_sx.v)); cl_fly.vy = DY[gone] * fmaxf(20, fabsf(cl_sy.v));
  cl_up = (Spring){0.5f * cv_01(hypotf(cl_sx.x, cl_sy.x) / 260), 0};
  cl_btn_at[gone == 1 ? CL_LET : gone == 2 ? CL_HEART : CL_KEEP] = now_at();
  if (gone == 1) { cl_gone[i] = 1; cl_ngone++; cl_freed += vault.items[i].bytes; sfx(SFX_DELETE); }
  else if (gone == 2) { char now[40]; now_iso(now, sizeof now); lv_liked(&vault, &vault.items[i], now); cl_kept++; sfx(SFX_DONE); }
  else { cl_kept++; sfx(SFX_TICK); }
  if (cl_nhist == 64) { memmove(cl_hist, cl_hist + 1, 63 * sizeof *cl_hist); memmove(cl_hway, cl_hway + 1, 63); cl_nhist--; }
  cl_hway[cl_nhist] = (signed char)gone; cl_hist[cl_nhist++] = cl_k;
  cl_k++;
  cl_sx = cl_sy = (Spring){0, 0};
  cl_come();
}
static void clean_undo(void) {
  if (!cl_nhist) { sfx_bump(); return; }
  held_stop();
  cl_k = cl_hist[--cl_nhist];
  const int i = cl_order[cl_k], way = cl_hway[cl_nhist];
  if (cl_gone[i]) { cl_gone[i] = 0; cl_ngone--; cl_freed -= vault.items[i].bytes; } else cl_kept--;
  cl_btn_at[CL_UNDO] = now_at();
  sfx(SFX_BACK);
  // (it comes back from the side it went to)
  cl_sx = (Spring){way == 1 ? -900 : way == 0 ? 900 : 0, 0}; cl_sy = (Spring){way == 2 ? -600 : 0, 0};
  cl_up = (Spring){1, 0}; cl_fly.at = 0;
  cl_come();
}
// (some of the vault's items have gone meanwhile, deleted on another device: to[] has where each is now, -1 gone)
static void clean_moved(const int *to, int n0) {
  if (!cl_order || !cl_gone || !cl_score) return;
  unsigned char *g = to ? calloc(vault.n + 1, 1) : NULL;
  if (screen == S_CLEAN) held_stop();
  cl_at = now_at(); cl_seen = 0; cl_freed = 0;
  if (!g || cl_of > n0) { free(g); cl_n = cl_k = cl_ngone = cl_nhist = 0; cl_fly.at = 0; cl_fly.item = -1; return; } // (not known: all looked at)
  int w = 0, k = 0;
  cl_ngone = cl_nhist = 0; // (what's decided stays, without its undo)
  for (int j = 0; j < cl_n; j++) {
    const int was = cl_order[j], i = to[was];
    if (j == cl_k) k = w;
    if (i < 0) continue;
    cl_order[w++] = i;
    if (cl_gone[was]) { g[i] = 1; cl_ngone++; cl_freed += vault.items[i].bytes; }
  }
  cl_k = cl_k >= cl_n ? w : k; cl_n = w;
  cl_fly.at = 0; cl_fly.item = -1;
  free(cl_gone);
  cl_gone = g; cl_of = vault.n;
}
// the ones let go, into _trash (from the end, so the numbers of the rest don't move under it)
static void clean_finish(void) {
  // (the list closed up at once; the index and the files by the saving thread)
  unsigned char *drop = calloc(vault.n + 1, 1);
  if (drop && cl_gone) memcpy(drop, cl_gone, cl_of < vault.n ? cl_of : vault.n);
  const int n = !cl_gone ? 0 : drop ? vault_drop_undo(drop) : no_memory(); // (a pill says how many, with an Undo)
  free(drop);
  if (n < 0) return; // (still to be let go)
  sfx(SFX_DONE);
  if (n) library_shrank();
  screen = S_LIBRARY;
}
static void cl_size(long long b, char *o, size_t cap) { // "240 MB"
  if (b >= 1024ll << 20) snprintf(o, cap, "%.1f GB", (double)b / (1024.0 * 1024 * 1024));
  else if (b >= 10ll << 20) snprintf(o, cap, "%d MB", (int)(b >> 20));
  else snprintf(o, cap, "%.1f MB", (double)b / 1048576.0);
}

// ---------- a card ----------
// What's on it: a texture and the part of it that's shown
typedef struct { vita2d_texture *t; float x, y, w, h; } ClFace;
static ClFace cl_whole(vita2d_texture *t) { return (ClFace){t, 0, 0, t ? vita2d_texture_get_width(t) : 0, t ? vita2d_texture_get_height(t) : 0}; }
static ClFace cl_still(int i) {
  vita2d_texture *t = big_item == i ? big_tex : NULL;
  for (int c = 0; c < 2 && !t; c++) if (bigc_item[c] == i) t = bigc_tex[c];
  return cl_whole(t ? t : thumb_of(i));
}
static void cl_shape(int i, const ClFace *f, float *w, float *h) { // (how large its card is: the video's or the picture's own shape)
  const LvItem *it = &vault.items[i];
  float a = it->width > 0 && it->height > 0 ? it->width / (float)it->height : f->t ? f->w / f->h : 0.75f;
  a = fmaxf(0.36f, fminf(3.2f, a));
  *h = fminf(CL_PH, CL_PW / a); *w = *h * a;
}
// A picture on a card with round corners, turned by so much round its middle; its edge runs out over a pixel, so that it's
// smooth however it's turned
static void cl_paint(const ClFace *f, float cx, float cy, float w, float h, float r, float turned, int a) {
  if (!f->t || f->w <= 0 || f->h <= 0 || a <= 0) return;
  ClFace g = *f;
  if (g.w / g.h > w / h) { const float n = g.h * w / h; g.x += (g.w - n) / 2; g.w = n; } else { const float n = g.w * h / w; g.y += (g.h - n) / 2; g.h = n; }
  if (turned == 0) { if (own_size(g.w, g.h, w, h)) { w = roundf(g.w); h = roundf(g.h); } cx = on_px(cx, w); cy = on_px(cy, h); }
  enum { ARC = 6, N = 4 * (ARC + 1) };
  static float ux[N], uy[N];
  if (ux[0] == 0) for (int k = 0; k < N; k++) { const float t = 1.5707963f * (k / (ARC + 1) + (k % (ARC + 1)) / (float)ARC); ux[k] = cosf(t) + 1e-6f; uy[k] = sinf(t); }
  const float co = cosf(turned), si = sinf(turned), iu = g.w / w / vita2d_texture_get_width(g.t), iv = g.h / h / vita2d_texture_get_height(g.t);
  const float u0 = g.x / vita2d_texture_get_width(g.t), v0 = g.y / vita2d_texture_get_height(g.t);
#define CL_AT(px, py) (vita2d_texture_vertex){cx + (px) * co - (py) * si, cy + (px) * si + (py) * co, 0.5f, u0 + ((px) + w / 2) * iu, v0 + ((py) + h / 2) * iv}
#define CL_EDGE(k, in_) CL_AT((w / 2 - r) * ((k) / (ARC + 1) % 3 ? -1 : 1) + (r - (in_)) * ux[k], (h / 2 - r) * ((k) / (ARC + 1) < 2 ? 1 : -1) + (r - (in_)) * uy[k])
  vita2d_texture_vertex *v = vita2d_pool_memalign((N + 2) * sizeof *v, 16);
  if (!v) return;
  v[0] = CL_AT(0, 0);
  for (int k = 0; k <= N; k++) { const int j = k % N; v[k + 1] = CL_EDGE(j, 1); }
  vita2d_draw_array_textured(g.t, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, N + 2, RGBA(255, 255, 255, a));
  for (int b = 0; b < 2; b++) { // (its last pixel: two thirds of it, then one)
    if (!(v = vita2d_pool_memalign((N + 1) * 2 * sizeof *v, 16))) return;
    for (int k = 0; k <= N; k++) { const int j = k % N; v[k * 2] = CL_EDGE(j, 1 - b * 0.5f); v[k * 2 + 1] = CL_EDGE(j, 0.5f - b * 0.5f); }
    vita2d_draw_array_textured(g.t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, (N + 1) * 2, RGBA(255, 255, 255, a * (2 - b) / 3));
  }
#undef CL_EDGE
#undef CL_AT
}
static int cl_moves(int i) { const LvItem *it = &vault.items[i]; return (is_video(it) || is_gif(it)) && !is_locked(i); }
static ClFace cl_reel(int i, float *much) { // (its moving preview, as in the Library, where there's one: how much of it shows)
  Loop *l = cl_moves(i) ? loop_on(0, item_key(i), 1) : NULL;
  *much = 0;
  if (!l) return (ClFace){0};
  const int k = l->k = loop_pic_at(l, l->k, l->t), q = k % l->per, leaf = l->leaf[k / l->per];
  if (leaf < 0) return (ClFace){0};
  *much = cv_soft(l->a);
  return (ClFace){leaf_tex(leaf), q % l->cols * l->cw + 1, q / l->cols * l->ch + 1, l->cw - 2, l->ch - 2};
}
static ClFace cl_film(const LvItem *it) { // (the video itself, once it plays)
  static unsigned went; // (a long one: on from a tenth of it, past what comes before it begins)
  vita2d_texture *t = held_frame(it);
  if (!held.plays) return (ClFace){0};
  if (vid) {
    lv_video_set_volume(vid, 0); // (looked at, one after the other: without its sound)
    if (lv_video_paused(vid)) lv_video_pause(vid, 0);
    if (went != cl_at) { went = cl_at; if (lv_video_duration(vid) > 180000) { lv_video_seek(vid, lv_video_duration(vid) / 10); return (ClFace){0}; } }
    if (!t || lv_video_seeking(vid)) return (ClFace){0};
    return (ClFace){t, 0, 0, lv_video_width(vid), lv_video_height(vid)};
  }
  return cl_whole(t);
}

// ---------- the page ----------
static int cl_pill(int b, float x, float w, const char *pad, const char *ic, const char *label, unsigned c, float near_) {
  const float y = CL_FOOT, h = 48;
  const int down = in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y - 6 && in.down_y < y + h + 8;
  { SOFT(1); pop_ring_at(cl_btn_at[b], x + w / 2, y + h / 2, 30, c); }
  GROUP(0, 0, sink(key_of(47, b, 1), down) * pop_sc_at(cl_btn_at[b]) * (1 + 0.1f * near_), x + w / 2, y + h / 2, 1);
  rrect_round(x, y, w, h, h / 2, mix_col4(with_alpha(SURF2, 235), with_alpha(c, 255), b < CL_UNDO ? 0.22f + 0.6f * near_ : 0));
  sheen(x, y, w, h, h / 2, 1, 0.35f, 14);
  const int lw = text_w(17, label), pw = text_w(17, pad), iw = ic ? 30 : 0;
  const float x0 = x + (w - lw - iw - pw - 10) / 2;
  const unsigned fg = mix_col(b < CL_UNDO ? mix_col(c, TEXT, 0.35f) : TEXT, TEXT, near_);
  text((int)x0, (int)y + 30, TEXT, 17, pad);
  if (ic) { if (b == CL_HEART) heart(x0 + pw + 20, y + h / 2, 9, fg); else icon_sc(ic, x0 + pw + 20, y + h / 2, 0.85f, fg); }
  text((int)(x0 + pw + 10 + iw), (int)y + 30, fg, 17, label);
  return hit((int)x, (int)y - 6, (int)w, (int)h + 14);
}
static float cl_tally(float xr, const char *ic, const char *s, unsigned c, unsigned key, int n) { // (how many went that way: a pill, up to xr; it beats as one more does)
  static int was[2]; static unsigned at[2];
  if (was[key] != n) { was[key] = n; at[key] = now_at(); }
  const float w = follow_from(key_of(47, key, 5), text_w(15, s) + 46, text_w(15, s) + 46, 0.3f), x = xr - w;
  GROUP(0, 0, pop_sc_at(at[key]), x + w / 2, 34, 1);
  rrect_round(x, 18, w, 32, 16, mix_col4(with_alpha(SURF2, 220), with_alpha(c, 255), 0.2f));
  icon_sc(ic, x + 19, 34, 0.7f, c);
  roll_text(key_of(47, key, 6), x + 33, 39, TEXT, 15, s, 0);
  return x - 8;
}
static void cl_facts(const LvItem *it, char *o, size_t cap) { // "Video 0:34 · Hentai · ★★ · never opened · 24 MB"
  size_t n = 0;
  const long long seen = lv_views_of(&vault, it);
  if (is_video(it) && it->duration > 0) n = (size_t)snprintf(o, cap, "Video  %d:%02d", (int)it->duration / 60, (int)it->duration % 60);
  else n = (size_t)snprintf(o, cap, "%s", is_video(it) ? "Video" : is_gif(it) ? "GIF" : "Picture");
  if (n < cap) n += (size_t)snprintf(o + n, cap - n, "  \u00b7  %.40s  \u00b7  %s", it->category ? it->category : "", it->quality >= 3 ? "\u2605\u2605\u2605" : it->quality == 2 ? "\u2605\u2605" : "\u2605");
  if (n < cap) n += (size_t)(seen ? snprintf(o + n, cap - n, "  \u00b7  opened %lld time%s", seen, seen == 1 ? "" : "s") : snprintf(o + n, cap - n, "  \u00b7  never opened"));
  if (it->bytes > 0 && n < cap) { char s[24]; cl_size(it->bytes, s, sizeof s); snprintf(o + n, cap - n, "  \u00b7  %s", s); }
  lv_utf8_whole(o);
}
// What's coming, there before its turn: the stills of the next ten, the next two pictures as large as they're shown, and the
// moving previews of this one and the next videos
static void cl_ahead(int still) {
  int want_[CL_AHEAD + 12], n = 0;
  for (int k = cl_k; k < cl_n && k <= cl_k + CL_AHEAD; k++) want_[n++] = cl_order[k];
  if (cl_confirm || cl_k >= cl_n) for (int k = cl_nhist - 1; k >= 0 && n < COUNT(want_); k--) if (cl_hway[k] == 1) want_[n++] = cl_order[cl_hist[k]];
  ask_thumbs(want_, n);
  const int prev = cl_nhist ? cl_order[cl_hist[cl_nhist - 1]] : -1;
  int next[2] = {-1, -1}, m = 0;
  for (int k = cl_k + 1; k < cl_n && k < cl_k + 6 && m < 2; k++) if (!cl_moves(cl_order[k])) next[m++] = cl_order[k];
  bigc_near[0] = next[0]; bigc_near[1] = cl_fly.at || next[1] < 0 ? prev : next[1]; // (the one on its way out stays sharp till it's gone)
  if (cl_k < cl_n && (big_item == cl_order[cl_k] || cl_moves(cl_order[cl_k])) && big_pref_item < 0 && !cl_fly.at && (drawn_no & 1) == 0)
    for (int k = 0; k < m; k++) if (bigc_item[0] != next[k] && bigc_item[1] != next[k] && next[k] != big_pref_bad) { big_ahead(next[k]); break; }
  LoopSeen seen[LOOP_SEEN + LOOP_NEXT]; int ns = 0, more = 0;
  for (int k = cl_k; k < cl_n && k < cl_k + 40 && more < 5; k++) if (cl_moves(cl_order[k])) { seen[ns + more] = (LoopSeen){item_key(cl_order[k]), cl_order[k]}; if (ns < 3) ns++; else more++; }
  loops_seen(0, seen, ns, more, (float)ROW_H, still ? 3 : 0);
}
static void cl_over(int took) { // (all of them looked at)
  static unsigned seen, at;
  if (fresh(&seen)) at = now_at();
  const float e = cv_out3(run(at, 22));
  GROUP(0, 16 * (1 - e), 1, 0, 0, e);
  empty_mark(cl_n ? "big_check" : "big_tray", CL_X, H / 2 - 110, ACC);
  title_center(CL_X, H / 2 - 30, TEXT, 26, cl_n ? "That's all of them" : "Nothing to look at here");
  char m[120], s[24];
  cl_size(cl_freed, s, sizeof s);
  if (cl_ngone) snprintf(m, sizeof m, "%d kept  \u00b7  %d to let go%s%s", cl_kept, cl_ngone, cl_freed > 0 ? "  \u00b7  frees " : "", cl_freed > 0 ? s : "");
  else snprintf(m, sizeof m, cl_n ? "All %d kept" : "The Library's filter shows none", cl_kept);
  text_center(CL_X, H / 2 + 4, DIM, 16, m);
  snprintf(m, sizeof m, cl_ngone ? "Let %d go" : "Done", cl_ngone);
  const float w = text_w(19, m) + 90, x = CL_X - w / 2, y = H / 2 + 34;
  {
    GROUP(0, 0, sink(key_of(47, 9, 1), in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y && in.down_y < y + 56), CL_X, y + 28, 1);
    rrect_round(x, y, w, 56, 28, cl_ngone ? RGBA(220, 70, 80, 255) : ACC);
    sheen(x, y, w, 56, 28, 1, 0.35f, 22);
    text((int)x + 26, (int)y + 35, cl_ngone ? TEXT : RGBA(20, 12, 16, 255), 19, "\u2715");
    text((int)x + 58, (int)y + 35, cl_ngone ? TEXT : RGBA(20, 12, 16, 255), 19, m);
  }
  if (took && ((in.pressed & SCE_CTRL_CROSS) || hit((int)x, (int)y, (int)w, 56))) { if (cl_ngone) cl_confirm = 1; else { sfx(SFX_BACK); screen = S_LIBRARY; } }
}
static void draw_clean(void) {
  const unsigned bad = RGBA(238, 82, 94, 255), good = RGBA(84, 214, 138, 255);
  vita2d_draw_rectangle(0, 0, W, H, BG);
  const Input all = in;
  if (cl_confirm) in_none();
  int decided = -1, back = 0, undo = 0;
  float l = 0, r = 0, h = 0;
  const int resting = !in.touching && fabsf(cl_sx.x) < 1 && fabsf(cl_sy.x) < 1;
  cl_ahead(resting);
  if (cl_k >= cl_n) { cl_over(1); undo = (in.pressed & SCE_CTRL_TRIANGLE) != 0; back = (in.pressed & SCE_CTRL_CIRCLE) != 0; }
  else {
    const int i = cl_order[cl_k];
    const LvItem *it = &vault.items[i];
    // the card follows the finger; let go of it far enough, or flicked, and it's decided (the
    // distance is read before it springs back)
    static int held_; // (decided by letting go, not by where the card is: one coming back after an undo starts out there)
    const int let_go = held_ && !in.touching, on_foot = in.down_y > CL_FOOT - 8;
    held_ = in.touching && !on_foot;
    if (held_) {
      cl_sx = (Spring){cl_sx.x + in.drag_dx, in.drag_dx / ft}; cl_sy = (Spring){cl_sy.x + in.drag_dy, in.drag_dy / ft};
    } else {
      float vx = in.flicked ? in.fvx : 0, vy = in.flicked ? in.fvy : 0;
      if (let_go && (cl_sx.x < -140 || vx < -14)) decided = 1;
      else if (let_go && (cl_sx.x > 140 || vx > 14)) decided = 0;
      else if (let_go && (cl_sy.x < -120 || vy < -14)) decided = 2;
      else { spring(&cl_sx, 0, 0.3f, 0.62f, 0.05f); spring(&cl_sy, 0, 0.3f, 0.62f, 0.05f); }
    }
    const float sx = cl_sx.x, sy = fminf(0, cl_sy.x), pulled = cv_01(hypotf(sx, sy) / 260);
    l = cv_01((-sx - 20) / 120); r = cv_01((sx - 20) / 120); h = fabsf(sx) < 60 ? cv_01((-sy - 20) / 100) : 0;
    // (the side it's pulled to lights up)
    if (l > 0) grad(0, 0, 260, H, bad, (int)(120 * l), 0, 1);
    if (r > 0) grad(W - 260, 0, 260, H, good, 0, (int)(110 * r), 1);
    if (h > 0) grad(0, 0, W, 200, ACC, (int)(120 * h), 0, 0);
    // the next one, waiting under it: it comes nearer as this one's pulled away
    if (cl_k + 1 < cl_n) {
      const int j = cl_order[cl_k + 1];
      const ClFace f = cl_still(j);
      const float u = 0.5f * pulled, sc = 0.86f + 0.14f * u;
      float w, hh;
      cl_shape(j, &f, &w, &hh);
      cl_paint(&f, CL_X, CL_Y + (1 - u) * 24, w * sc, hh * sc, 18, 0, (int)(34 + 150 * u));
    }
    {
      const float up = spring(&cl_up, 1, 0.3f, 0.8f, 0.002f), sc = 0.86f + 0.14f * up, turned = sx / 300.0f * 0.25f, cx = CL_X + sx, cy = CL_Y + sy + fabsf(sx) * 0.1f + (1 - up) * 24;
      const int a = (int)(34 + 221 * cv_01(up));
      // (its film: once it's been the one for a moment, and the one before it is off the screen)
      if (!cl_fly.at && !held.plays && cl_moves(i) && now_at() - cl_at > 12 && !cl_confirm) held_play(it);
      const ClFace film = cl_fly.at ? (ClFace){0} : cl_film(it), still = cl_still(i);
      float much; const ClFace reel = cl_reel(i, &much);
      glide(&cl_seen, film.t != NULL, 0.18f, 0.01f);
      const float shows = film.t ? cv_01(cl_seen) : 0;
      float w, hh;
      cl_shape(i, &still, &w, &hh);
      if (film.t && film.w > 0) { const float as = film.w / film.h; hh = fminf(CL_PH, CL_PW / as); w = hh * as; }
      w = follow_from(key_of(47, 1, 8), cl_at == now_at() ? w : w, w, 0.25f); hh = follow_from(key_of(47, 2, 8), hh, hh, 0.25f);
      if (up > 0.5f) glow_box(cx - w * sc / 2, cy - hh * sc / 2 + 10, w * sc, hh * sc, 18, 28, RGBA(0, 0, 0, (int)(150 * cv_01(up * 2 - 1))));
      if (still.t && shows < 1) cl_paint(&still, cx, cy, w * sc, hh * sc, 18, turned, a);
      else if (!still.t && shows < 1) { if (tstate[i] == 3) blank_card(roundf(cx) - 150, roundf(cy) - 110, 300, 220, 14, "No picture"); else { skeleton(cx - w * sc / 2, cy - hh * sc / 2, w * sc, hh * sc, 18); spinner(cx, cy, 20); } }
      if (reel.t && shows < 1) cl_paint(&reel, cx, cy, w * sc, hh * sc, 18, turned, (int)(a * much));
      if (shows > 0) { cl_paint(&film, cx, cy, w * sc, hh * sc, 18, turned, (int)(a * shows)); live(); }
      if (resting && vid && shows > 0 && lv_video_duration(vid) > 0) { // (how far it is: a thin line at its foot)
        const float f = fminf(1, lv_video_pos(vid) / (float)lv_video_duration(vid)), bx = cx - w / 2 + 20, bw = w - 40, by = cy + hh / 2 - 16;
        rrect(bx, by, bw, 4, 2, RGBA(255, 255, 255, 70)); rrect(bx, by, fmaxf(4, bw * f), 4, 2, ACC);
      }
      // (what letting go of it now would do: on the card)
      const float m = fmaxf(l, fmaxf(r, h));
      if (m > 0) {
        const unsigned c = l > 0 ? bad : r > 0 ? good : ACC;
        SOFT(1);
        GROUP(0, 0, 0.6f + 0.4f * cv_back(m), cx, cy, m);
        circle(cx, cy, 52, RGBA(0, 0, 0, 90)); circle(cx, cy, 48, with_alpha(c, 240));
        if (l > 0) icon_sc("trash", cx, cy, 1.7f, TEXT); else if (r > 0) icon_sc("check", cx, cy, 1.7f, TEXT); else heart(cx, cy, 19, TEXT);
        text_center((int)cx, (int)cy + 82, TEXT, 20, l > 0 ? "Let go" : r > 0 ? "Keep" : "Heart");
      }
    }
    // --- the head: how far, what it is, how many went which way ---
    rrect_round(24, 6, W - 48, 4, 2, with_alpha(TEXT, 28));
    rrect_round(24, 6, fmaxf(4, (W - 48) * follow_from(key_of(47, 1, 7), cl_k, cl_k, 0.2f) / cl_n), 4, 2, ACC);
    char m[200], s[24];
    float xr = W - 24;
    snprintf(m, sizeof m, "%d", cl_kept); xr = cl_tally(xr, "check", m, good, 0, cl_kept);
    if (cl_freed > 0) { cl_size(cl_freed, s, sizeof s); snprintf(m, sizeof m, "%d \u00b7 %s", cl_ngone, s); } else snprintf(m, sizeof m, "%d", cl_ngone);
    xr = cl_tally(xr, "trash", m, bad, 1, cl_ngone);
    snprintf(m, sizeof m, "%d", cl_k + 1);
    int nw = title_w(24, m);
    roll_text(key_of(47, 3, 7), 24, 43, TEXT, 24, m, 0);
    snprintf(m, sizeof m, "of %d", cl_n);
    text(24 + nw + 9, 43, FAINT, 15, m);
    nw += 9 + text_w(15, m) + 24;
    cl_facts(it, m, sizeof m);
    text_fit(24 + nw, 42, DIM, 15, m, (int)xr - 24 - nw - 8);
    // --- the foot: for a tap instead of a swipe, each growing as the card goes its way ---
    if (cl_pill(CL_LET, 236, 156, "\u21e6", "trash", "Let go", bad, l)) decided = 1;
    if (cl_pill(CL_HEART, 406, 148, "\u21e7", "heart", "Heart", ACC, h)) decided = 2;
    if (cl_pill(CL_KEEP, 568, 156, "\u21e8", "check", "Keep", good, r)) decided = 0;
    { GROUP(0, 0, 1, 0, 0, 0.35f + 0.65f * on_off(key_of(47, 4, 7), cl_nhist > 0)); undo = cl_pill(CL_UNDO, 24, 122, "\u25b3", NULL, "Undo", TEXT, 0) && cl_nhist; }
    back = cl_pill(CL_DONE, W - 24 - 122, 122, "\u25cb", NULL, "Finish", TEXT, 0);
    { // (one push, one item: the D-pad and the stick held press again elsewhere, and here that let go of three at once)
      static int spent;
      if (!(in.now & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP)) && fabsf(in.lx) < 0.35f && fabsf(in.ly) < 0.35f) spent = 0;
      const int by_pad = spent ? -1 : in.pressed & SCE_CTRL_LEFT ? 1 : in.pressed & SCE_CTRL_RIGHT ? 0 : in.pressed & SCE_CTRL_UP ? 2 : -1;
      if (by_pad >= 0) { decided = by_pad; spent = 1; }
    }
    undo |= (in.pressed & SCE_CTRL_TRIANGLE) != 0; back |= (in.pressed & SCE_CTRL_CIRCLE) != 0;
    if (decided >= 0) { clean_next(decided); undo = back = 0; }
  }
  // the one just decided, flying off the way it went, faster and faster (a video playing on till it's gone)
  if (cl_fly.item >= 0 && cl_fly.at) {
    const float n = run(cl_fly.at, CL_FLY) * CL_FLY;
    if (n >= CL_FLY || cl_fly.item >= vault.n) { cl_fly.at = 0; if (cl_fly.film) held_stop(); cl_fly.film = 0; }
    else {
      const LvItem *it = &vault.items[cl_fly.item];
      ClFace f = cl_fly.film ? cl_film(it) : (ClFace){0};
      if (!f.t) f = cl_still(cl_fly.item);
      float w, hh;
      cl_shape(cl_fly.item, &f, &w, &hh);
      const float sc = 1 - 0.1f * n / CL_FLY;
      const float x = cl_fly.x + cl_fly.vx * n + (cl_fly.vx > 0 ? 1 : cl_fly.vx < 0 ? -1 : 0) * n * n * 1.6f, y = cl_fly.y + cl_fly.vy * n + (cl_fly.vy < 0 ? -1.4f : 0) * n * n;
      cl_paint(&f, CL_X + x, CL_Y + y + fabsf(x) * 0.1f, w * sc, hh * sc, 18, x / 300.0f * 0.25f, (int)(255 * (1 - cv_part(n, 8, CL_FLY))));
    }
  }
  if (undo) clean_undo();
  if (back) { if (cl_ngone) cl_confirm = 1; else { sfx(SFX_BACK); screen = S_LIBRARY; } }
  in = all;
  if (screen != S_CLEAN) { held_stop(); return; }
  if (!cl_confirm) return;
  // (all of them looked at, or enough: once more, before anything goes)
  static int asked; static unsigned seen;
  if (fresh(&seen)) { asked = 0; sfx(SFX_OPEN); held_stop(); }
  enum { ww = 640, wh = 262, wx = (W - ww) / 2, wy = (H - wh) / 2 };
  WINDOW(123, GO_BACK, wx, wy, ww, wh);
  popup_backdrop(130, win_up);
  rrect_round(wx, wy, ww, wh, 28, SURF);
  sheen(wx, wy, ww, wh, 28, 1, 0.3f, 14);
  char m[120], s[24];
  cl_size(cl_freed, s, sizeof s);
  snprintf(m, sizeof m, "Let %d go?", cl_ngone);
  title_center(CL_X, wy + 44, TEXT, 24, m);
  snprintf(m, sizeof m, "%s%sinto the vault's _trash, where the PC can restore them", cl_freed > 0 ? s : "", cl_freed > 0 ? ", " : "They go ");
  text_center(CL_X, wy + 70, DIM, 14, m);
  { // (which: the last few of them)
    int l_[8], n = 0;
    for (int k = cl_nhist - 1; k >= 0 && n < 8; k--) if (cl_hway[k] == 1) l_[n++] = cl_order[cl_hist[k]];
    const float tw = 62, g = 10, x0 = CL_X - (n * tw + (n - 1) * g) / 2;
    for (int k = 0; k < n; k++) {
      const float e = win_item(1 + k / 2), x = x0 + k * (tw + g), y = wy + 86;
      GROUP(0, 12 * (1 - e), 0.8f + 0.2f * e, x + tw / 2, y + 42, e);
      vita2d_texture *t = thumb_of(l_[k]);
      if (t) draw_cover_round(t, x, y, tw, 84, 10, 0xFFFFFFFFu); else skeleton(x, y, tw, 84, 10);
      if (k == n - 1 && cl_ngone > n) { char b[16]; snprintf(b, sizeof b, "+%d", cl_ngone - n); rrect_round(x, y, tw, 84, 10, RGBA(0, 0, 0, 150)); text_center((int)(x + tw / 2), (int)y + 48, TEXT, 17, b); }
    }
  }
  const float by = wy + 190;
  const int yes = (in.pressed & SCE_CTRL_CROSS) || hit(CL_X - 250, (int)by, 240, 52), no = (in.pressed & SCE_CTRL_CIRCLE) || hit(CL_X + 10, (int)by, 240, 52);
  for (int b = 0; b < 2; b++) {
    const int bx = b ? CL_X + 10 : CL_X - 250, down = in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + 240 && in.down_y >= by && in.down_y < by + 52;
    GROUP(0, 14 * (1 - win_item(2 + b)), sink(key_of(47, b, 2), down), bx + 120, by + 26, win_item(2 + b));
    rrect_round(bx, by, 240, 52, 26, b ? SURF2 : RGBA(220, 70, 80, 255));
    text_center(bx + 120, (int)by + 33, TEXT, 18, b ? "\u25cb Keep them all" : "\u2715 Let them go");
  }
  win_done(24);
  if (!asked) { asked = 1; return; } // (the press that opened it isn't its answer)
  if (yes) { cl_confirm = 0; clean_finish(); }
  else if (no) { cl_confirm = 0; screen = S_LIBRARY; say("Nothing deleted"); }
}
// ---------- the health check ----------
typedef struct { int missing, stale_views, dup_ids, orphans, no_size; } Health;
static Health hc;
static unsigned hc_at; // (when the look round ended: the checks pop in from then)
// (on a thread of its own: a big vault's Media folder takes seconds to go through. st: 1 being looked at, 2 there, in
//  out; void: asked for anew meanwhile, or the vault has changed)
static struct { volatile int st, stop; int reads, vg; char root[512]; Health out; } hj;
static const char *base_of(const char *p) { const char *s = p ? strrchr(p, '/') : NULL; return s ? s + 1 : p; }
static int cmp_h64(const void *a, const void *b) { const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }
static int hc_still(void) { return loaded_vault && vault_reads == hj.reads && vgen == hj.vg && !hj.stop; } // (vmx held)
static void *health_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  Health h = {0};
  // (the ids and the files' names, by their hashes, sorted once: a duplicate is next to its twin, and a file in
  //  Media/ is looked up by halving. Taken from the vault a few hundred at a time, never holding it up for long)
  int n = 0, nv = 0, nfiles = 0, ok = 1;
  uint64_t *ids = NULL, *files = NULL;
  unsigned char *used = NULL;
  pthread_mutex_lock(&vmx);
  if (hc_still()) { n = vault.n; nv = vault.nviews; }
  pthread_mutex_unlock(&vmx);
  ids = malloc((n + 1) * sizeof *ids); files = malloc((n + 1) * sizeof *files); used = calloc(nv + 1, 1);
  ok = ids && files && used;
  for (int i = 0; ok && i < n;) {
    pthread_mutex_lock(&vmx);
    if ((ok = hc_still() && vault.n >= n)) for (const int e = i + 256 < n ? i + 256 : n; i < e; i++) {
      const LvItem *it = &vault.items[i];
      const LvHot *q = &vault.hot[i];
      ids[i] = lv_hash64(it->id);
      if (it->path) files[nfiles++] = lv_hash64(base_of(it->path)); else h.missing++;
      if (!it->width && q->kind == LV_IMAGE) h.no_size++;
      if (q->view >= 0 && q->view < nv) used[q->view] = 1;
    }
    pthread_mutex_unlock(&vmx);
  }
  if (ok) {
    qsort(ids, n, sizeof *ids, cmp_h64);
    for (int i = 1; i < n; i++) h.dup_ids += ids[i] == ids[i - 1];
    qsort(files, nfiles, sizeof *files, cmp_h64);
    for (int k = 0; k < nv; k++) h.stale_views += !used[k];
    // files in Media/ that no row has
    char dir[700];
    snprintf(dir, sizeof dir, "%s/Media", hj.root);
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && !hj.stop && (e = readdir(d))) {
      if (e->d_name[0] == '.') continue;
      const uint64_t k = lv_hash64(e->d_name);
      h.orphans += !bsearch(&k, files, nfiles, sizeof *files, cmp_h64);
    }
    if (d) closedir(d);
  }
  free(ids); free(files); free(used);
  hj.out = h;
  flag_set(hj.st, 2);
  return NULL;
}
// (each frame of its page: 1 once hc is what the vault's like now)
static int hc_has; // (hc: worked out)
static int health_look(void) {
  if (hc_has) return 1;
  if (hj.st == 2 && flag_get(hj.st) == 2) {
    const int good = !hj.stop && hj.reads == vault_reads && hj.vg == vgen;
    hj.st = 0;
    if (good) { hc = hj.out; hc_has = 1; hc_at = now_at(); return 1; }
  }
  if (!hj.st) {
    hj.stop = 0; hj.reads = vault_reads; hj.vg = vgen; hj.st = 1;
    snprintf(hj.root, sizeof hj.root, "%s", vault.root);
    if (!aside(health_main, NULL, 64)) health_main(NULL);
  }
  return 0;
}
static void health_again(void) { hc_has = 0; if (hj.st) hj.stop = 1; }
static int hc_sel;
static void draw_health(void) {
  title(30, 45, TEXT, 28, "Health check");
  if (!health_look()) {
    // (its rings only once it's been a moment: a small vault is through at once)
    static unsigned seen, from;
    if (fresh(&seen)) from = now_at() + 8;
    const float u = run(from, 12);
    GROUP(0, 0, 0.8f + 0.2f * u, W / 2, H / 2, u);
    spinner(W / 2, H / 2, 22);
    text_center(W / 2, H / 2 + 50, DIM, 16, "Looking through the vault\u2026");
    if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); health_again(); screen = S_SETTINGS; }
    return;
  }
  struct { const char *ic, *what; int n; const char *fix; } rows[] = {
    {"file_x", "Items whose file isn't on the card", hc.missing,
      vault.unlisted ? "A folder couldn't be read: open the vault again before any row's removed" : "✕ removes their rows (their thumbnails go with them)"},
    {"eye_off", "Counts for items that are gone (views.csv)", hc.stale_views, "✕ drops them"},
    {"stack", "Items listed twice", hc.dup_ids, "The PC's health check fixes these"},
    {"orphan", "Files in Media no item points to", hc.orphans, "Left as they are: the PC's health check can add them back"},
    {"ruler", "Pictures without their size", hc.no_size, "Harmless: shown at the size they turn out to be"},
  };
  icon("pulse", text_w(26, "Health check") + 48, 36, ACC);
  int all_ok = 1;
  for (int k = 0; k < 5; k++) {
    int y = 70 + k * 72;
    if (rows[k].n) all_ok = 0;
    const float e = cv_out3(run(hc_at + (unsigned)(k * 3), 18)), lit = on_off(key_of(48, k, 1), k == hc_sel); // (a row after the one above)
    const int down = in.touching && !in.moved && in.down_x >= 30 && in.down_x < W - 30 && in.down_y >= y && in.down_y < y + 64;
    GROUP(0, 20 * (1 - e), sink(key_of(48, k, 2), down), W / 2, y + 32, e);
    rrect(30, y, W - 60, 64, 14, mix_col(SURF, SURF2, lit));
    if (lit > 0) { SOFT(lit < 1); rrect(30, y + 32 * (1 - lit), 5, 64 * lit, 3, ACC); }
    char b[16];
    snprintf(b, sizeof b, "%d", rows[k].n);
    // (each kind its mark, in a small bubble: the accent's when something's wrong, green when not)
    unsigned good = RGBA(90, 220, 140, 255), mc = rows[k].n ? ACC2 : good;
    circle(66, y + 32, 19, with_alpha(mc, 38));
    icon(rows[k].ic, 66, y + 32, mc);
    text(98, y + 28, TEXT, 17, rows[k].what);
    text(98, y + 52, FAINT, 14, rows[k].n ? rows[k].fix : "All good");
    if (rows[k].n) text(W - 60 - text_w(22, b), y + 40, ACC2, 22, b);
    else { // (nothing wrong: a check that pops in, a row after the one above)
      icon_pop("check", W - 72, y + 32, cv_back(run(hc_at + (unsigned)(10 + k * 5), 16)), good);
    }
    if (hit(30, y, W - 60, 64)) { hc_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  if (all_ok) { // (once the last of them has its check)
    const float e = cv_out3(run(hc_at + 34, 18));
    GROUP(16 * (1 - e), 0, 1, 0, 0, e);
    icon_pop("check", 42, H - BAR - 20, cv_back(run(hc_at + 34, 18)), RGBA(90, 220, 140, 255)); text(58, H - BAR - 14, RGBA(90, 220, 140, 255), 16, "Everything's in order.");
  }
  if (in.pressed & SCE_CTRL_DOWN) hc_sel = (hc_sel + 1) % 5;
  if (in.pressed & SCE_CTRL_UP) hc_sel = (hc_sel + 4) % 5;
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_CROSS) {
    if (hc_sel == 0 && hc.missing) {
      if (vault.unlisted) { sfx_nope(); say("A folder of the vault couldn't be read, so their files may be there. Open the vault again first"); }
      else {
        undo_commit();
        unsigned char *gone = calloc(vault.n + 1, 1);
        for (int i = 0; gone && i < vault.n; i++) gone[i] = !vault.items[i].path;
        const int n = vault_drop(gone);
        if (n > 0) library_shrank();
        free(gone);
        if (n >= 0) sfx(SFX_DONE);
        health_again();
      }
    } else if (hc_sel == 1 && hc.stale_views) {
      // (views.csv written again from the rows still in use)
      pthread_mutex_lock(&vmx);
      int w = 0;
      int *to = malloc((vault.nviews + 1) * sizeof *to);
      for (int k = 0; to && k < vault.nviews; k++) to[k] = -1;
      for (int i = 0; to && i < vault.n; i++) { int v = vault.items[i].view; if (v >= 0 && v < vault.nviews) to[v] = 1; }
      for (int k = 0; to && k < vault.nviews; k++) if (to[k] == 1) { vault.views[w] = vault.views[k]; to[k] = w++; } // (the strings move with their rows)
      for (int i = 0; to && i < vault.n; i++) { int v = vault.items[i].view; if (v >= 0 && v < vault.nviews) { vault.items[i].view = to[v]; vault.hot[i].view = to[v]; } }
      if (to) vault.nviews = w;
      free(to);
      vault.views_dirty = 1;
      pthread_mutex_unlock(&vmx);
      views_save_async();
      sfx(vault.views_dirty ? SFX_ERROR : SFX_DONE);
      health_again();
    } else sfx_nope(); // (nothing the Vita can put right there)
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); health_again(); screen = S_SETTINGS; }
  draw_bar();
}
