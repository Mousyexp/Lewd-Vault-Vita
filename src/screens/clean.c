// Clean up, as the phone's: one picture at a time, swipe it away (or ←) to let it go, keep it (→),
// undo (△); nothing is deleted until the end, when the ones let go go into the vault's _trash at once.
// And the health check: what's wrong in the vault and what can be put right. Compiled inside main.c.

static int *cl_order, cl_n, cl_k;   // the items to look at (never opened first, then the least seen)
static unsigned char *cl_gone;      // per item: let go (of those there were as it was opened: one saved since isn't)
static int cl_of;                   // (how many those are)
static int cl_ngone, cl_kept;
static int cl_hist[64], cl_nhist;   // (for undo)
static signed char cl_hway[64];     // (and the way each went: 0 kept, 1 let go, 2 hearted)
static Spring cl_sx, cl_sy;         // (how far the card is from its place: under the finger, or on its way back)
static Spring cl_up;                // (how far the card has come up from under the one before it: 0 to 1)
static int cl_confirm;
// (the card on its way off the screen after a decision: since when, from where, how fast, which item)
static struct { unsigned at; float x, y, vx, vy; int item; } cl_fly = {.item = -1};
static unsigned cl_btn_at[3];       // (each button's last press)

#define CL_PW (W - 160) // (the most room its picture has)
#define CL_PH (H - 130)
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
  cl_n = cl_k = cl_ngone = cl_kept = cl_nhist = cl_confirm = 0;
  cl_sx = cl_sy = (Spring){0, 0}; cl_up = (Spring){0, 0};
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
// gone: 1 let go, 0 keep, 2 keep and heart it (it sorts to Most loved)
static void clean_next(int gone) {
  int i = cl_order[cl_k];
  static const signed char DX[3] = {1, -1, 0}, DY[3] = {0, 0, -1};
  cl_fly.item = i; cl_fly.at = now_at();
  cl_fly.x = cl_sx.x; cl_fly.y = fminf(0, cl_sy.x); // (from where the finger left it, at its speed or faster)
  cl_fly.vx = DX[gone] * fmaxf(26, fabsf(cl_sx.v)); cl_fly.vy = DY[gone] * fmaxf(20, fabsf(cl_sy.v));
  cl_up = (Spring){0.5f * cv_01(hypotf(cl_sx.x, cl_sy.x) / 260), 0};
  cl_btn_at[gone == 1 ? 0 : gone == 2 ? 1 : 2] = now_at();
  if (gone == 1) { cl_gone[i] = 1; cl_ngone++; sfx(SFX_DELETE); }
  else if (gone == 2) { char now[40]; now_iso(now, sizeof now); lv_liked(&vault, &vault.items[i], now); cl_kept++; sfx(SFX_DONE); }
  else { cl_kept++; sfx(SFX_TICK); }
  if (cl_nhist == 64) { memmove(cl_hist, cl_hist + 1, 63 * sizeof *cl_hist); memmove(cl_hway, cl_hway + 1, 63); cl_nhist--; }
  cl_hway[cl_nhist] = (signed char)gone; cl_hist[cl_nhist++] = cl_k;
  cl_k++;
  cl_sx = cl_sy = (Spring){0, 0};
  if (cl_k < cl_n) ask_big(cl_order[cl_k]);
}
// (some of the vault's items have gone meanwhile, deleted on another device: to[] has where each is now, -1 gone)
static void clean_moved(const int *to, int n0) {
  if (!cl_order || !cl_gone || !cl_score) return;
  unsigned char *g = to ? calloc(vault.n + 1, 1) : NULL;
  if (!g || cl_of > n0) { free(g); cl_n = cl_k = cl_ngone = cl_nhist = 0; cl_fly.at = 0; cl_fly.item = -1; return; } // (not known: all looked at)
  int w = 0, k = 0;
  cl_ngone = cl_nhist = 0; // (what's decided stays, without its undo)
  for (int j = 0; j < cl_n; j++) {
    const int was = cl_order[j], i = to[was];
    if (j == cl_k) k = w;
    if (i < 0) continue;
    cl_order[w++] = i;
    if (cl_gone[was]) { g[i] = 1; cl_ngone++; }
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
// A card of it: its picture, sc times the size it has at rest, turned
static void cl_card(vita2d_texture *t, float x, float y, float sc, float turned, int a) {
  const float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t), s = fminf(CL_PW / tw, CL_PH / th) * sc;
  if (sc == 1 && turned == 0 && a == 255 && own_size(tw, th, tw * s, th * s)) { vita2d_draw_texture(t, on_px(x, tw) - tw / 2, on_px(y, th) - th / 2); return; }
  vita2d_draw_texture_tint_scale_rotate(t, x, y, s, s, turned, RGBA(255, 255, 255, a));
}
static vita2d_texture *cl_pic(int i) { vita2d_texture *t = big_item == i ? big_tex : thumb_of(i); if (!t) { int w[1] = {i}; ask_thumbs(w, 1); } return t; }
static void draw_clean(void) {
  enum { CX = W / 2, CY = H / 2 - 20 };
  const unsigned bad = RGBA(220, 70, 80, 255), good = RGBA(70, 190, 120, 255);
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
  const Input all = in;
  if (cl_confirm) in_none();
  if (cl_k >= cl_n) {
    static unsigned seen, at;
    if (fresh(&seen)) at = now_at();
    const float e = cv_out3(run(at, 22));
    GROUP(0, 16 * (1 - e), 1, 0, 0, e);
    empty_mark(cl_n ? "big_check" : "big_tray", CX, H / 2 - 100, ACC);
    title_center(CX, H / 2 - 20, TEXT, 24, cl_n ? "That's all of them" : "Nothing to look at here");
    char m[96];
    snprintf(m, sizeof m, "%d kept, %d to let go  ·  ✕ done  ·  △ undo", cl_kept, cl_ngone);
    text_center(CX, H / 2 + 14, DIM, 16, m);
    if (in.pressed & SCE_CTRL_CROSS) { if (cl_ngone) cl_confirm = 1; else screen = S_LIBRARY; }
  } else {
    const int i = cl_order[cl_k];
    vita2d_texture *t = cl_pic(i);
    // the card follows the finger; let go of it far enough, or flicked, and it's decided (the
    // distance is read before it springs back)
    int decided = -1;
    static int held; // (decided by letting go, not by where the card is: one coming back after an undo starts out there)
    const int let_go = held && !in.touching;
    held = in.touching;
    if (in.touching) {
      cl_sx = (Spring){cl_sx.x + in.drag_dx, in.drag_dx / ft}; cl_sy = (Spring){cl_sy.x + in.drag_dy, in.drag_dy / ft};
    } else {
      float vx = in.flicked ? in.fvx : 0, vy = in.flicked ? in.fvy : 0;
      if (let_go && (cl_sx.x < -140 || vx < -14)) decided = 1;
      else if (let_go && (cl_sx.x > 140 || vx > 14)) decided = 0;
      else if (let_go && (cl_sy.x < -120 || vy < -14)) decided = 2;
      else { spring(&cl_sx, 0, 0.3f, 0.62f, 0.05f); spring(&cl_sy, 0, 0.3f, 0.62f, 0.05f); }
    }
    const float sx = cl_sx.x, sy = fminf(0, cl_sy.x), pulled = cv_01(hypotf(sx, sy) / 260);
    // the next one, waiting under it (its thumbnail asked for now, so it's there when it comes up): it comes nearer
    // as this one's pulled away
    if (cl_k + 1 < cl_n) {
      vita2d_texture *tn = cl_pic(cl_order[cl_k + 1]);
      const float u = 0.5f * pulled;
      if (tn) cl_card(tn, CX, CY + (1 - u) * 24, 0.86f + 0.14f * u, 0, (int)(40 + 150 * u));
    }
    {
      const float up = spring(&cl_up, 1, 0.3f, 0.8f, 0.002f);
      if (t) cl_card(t, CX + sx, CY + sy + fabsf(sx) * 0.1f + (1 - up) * 24, 0.86f + 0.14f * up, sx / 300.0f * 0.25f, (int)(40 + 215 * cv_01(up)));
      else if (tstate[i] == 3) blank_card(roundf(CX + sx) - 150, roundf(CY + sy) - 110, 300, 220, 14, "No picture");
      else spinner(CX + sx, H / 2, 22);
    }
    { // (what letting go of it now would do)
      const float l = cv_01((-sx - 20) / 120), r = cv_01((sx - 20) / 120), h = fabsf(sx) < 60 ? cv_01((-sy - 20) / 100) : 0;
      if (l > 0) { GROUP(0, 0, 0.7f + 0.3f * cv_back(l), CX - 300, H / 2 - 10, l); text_center(CX - 300, H / 2, RGBA(240, 80, 90, 235), 30, "LET GO"); }
      if (r > 0) { GROUP(0, 0, 0.7f + 0.3f * cv_back(r), CX + 300, H / 2 - 10, r); text_center(CX + 300, H / 2, RGBA(90, 220, 140, 235), 30, "KEEP"); }
      if (h > 0) { SOFT(1); heart(CX, 70, 10 + 8 * cv_back(h), with_alpha(ACC, (int)(235 * h))); }
      // three big round buttons along the foot, for a tap instead of a swipe: each grows as the card goes its way
      static const int bx[3] = {CX - 150, CX, CX + 150};
      static const char *bl[3] = {"Let go", "Heart", "Keep"};
      const unsigned bc[3] = {bad, ACC, good};
      const float near_[3] = {l, h, r};
      for (int b = 0; b < 3; b++) {
        const int down = in.touching && !in.moved && hypotf(in.down_x - bx[b], in.down_y - (H - 52)) < 34;
        pop_ring_at(cl_btn_at[b], bx[b], H - 52, 28, bc[b]);
        {
          GROUP(0, 0, sink(key_of(47, b, 1), down) * pop_sc_at(cl_btn_at[b]) * (1 + 0.16f * near_[b]), bx[b], H - 52, 1);
          circle(bx[b], H - 52, 30, with_alpha(SURF2, 230));
          circle(bx[b], H - 52, 27, with_alpha(bc[b], (int)(60 + 100 * near_[b])));
          if (b == 0) icon("xmark", bx[b], H - 52, bc[b]);
          else if (b == 1) heart(bx[b], H - 52, 9, bc[b]);
          else icon("chev_r", bx[b], H - 52, bc[b]);
        }
        text_center(bx[b], H - 8, FAINT, 12, bl[b]);
        if (hit(bx[b] - 34, H - 86, 68, 68)) decided = b == 0 ? 1 : b == 1 ? 2 : 0;
      }
    }
    const LvItem *it = &vault.items[i];
    char m[200];
    snprintf(m, sizeof m, "%d of %d  ·  seen %lld  ·  %d★  ·  %s", cl_k + 1, cl_n, lv_views_of(&vault, it), it->quality, it->category);
    text_center(CX, 30, DIM, 15, m);
    text(16, H - 12, FAINT, 12, "\u2190 let go  \u2192 keep  \u2191 heart  \u25b3 undo  \u25cb finish");
    if (in.pressed & SCE_CTRL_LEFT) decided = 1;
    else if (in.pressed & SCE_CTRL_RIGHT) decided = 0;
    else if (in.pressed & SCE_CTRL_UP) decided = 2;
    if (decided >= 0) { clean_next(decided); in.pressed = 0; in.tap = 0; }
  }
  // the one just decided, flying off the way it went, faster and faster
  if (cl_fly.item >= 0 && cl_fly.at) {
    enum { FLY = 22 };
    const float n = run(cl_fly.at, FLY) * FLY;
    vita2d_texture *t = big_item == cl_fly.item ? big_tex : thumb_of(cl_fly.item);
    if (n >= FLY) cl_fly.at = 0;
    else if (t) {
      const float x = cl_fly.x + cl_fly.vx * n + (cl_fly.vx > 0 ? 1 : cl_fly.vx < 0 ? -1 : 0) * n * n * 1.6f, y = cl_fly.y + cl_fly.vy * n + (cl_fly.vy < 0 ? -1.4f : 0) * n * n;
      cl_card(t, CX + x, CY + y + fabsf(x) * 0.1f, 1 - 0.1f * n / FLY, x / 300.0f * 0.25f, (int)(255 * (1 - cv_part(n, 8, FLY))));
    }
  }
  if ((in.pressed & SCE_CTRL_TRIANGLE) && cl_nhist) {
    cl_k = cl_hist[--cl_nhist];
    int i = cl_order[cl_k];
    if (cl_gone[i]) { cl_gone[i] = 0; cl_ngone--; } else cl_kept--;
    sfx(SFX_BACK);
    // (it comes back from the side it went to)
    const int way = cl_hway[cl_nhist];
    cl_sx = (Spring){way == 1 ? -900 : way == 0 ? 900 : 0, 0}; cl_sy = (Spring){way == 2 ? -600 : 0, 0};
    cl_up = (Spring){1, 0}; cl_fly.at = 0;
    ask_big(i);
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { if (cl_ngone) cl_confirm = 1; else { sfx(SFX_BACK); screen = S_LIBRARY; } }
  in = all;
  if (!cl_confirm || screen != S_CLEAN) return;
  // (all of them looked at, or enough: once more, before anything goes)
  static int asked; static unsigned seen;
  if (fresh(&seen)) { asked = 0; sfx(SFX_OPEN); }
  enum { ww = 620, wh = 170, wx = (W - ww) / 2, wy = (H - wh) / 2 };
  WINDOW(123, GO_BACK, wx, wy, ww, wh);
  popup_backdrop(130, win_up);
  rrect(wx, wy, ww, wh, 24, SURF);
  char m[120];
  snprintf(m, sizeof m, "Let %d go? They go into the vault's _trash", cl_ngone);
  title_center(CX, wy + 44, TEXT, 21, m);
  text_center(CX, wy + 68, DIM, 14, "(the PC can restore them)");
  const int yes = (in.pressed & SCE_CTRL_CROSS) || hit(CX - 230, wy + 96, 220, 48), no = (in.pressed & SCE_CTRL_CIRCLE) || hit(CX + 10, wy + 96, 220, 48);
  for (int b = 0; b < 2; b++) {
    const int bx = b ? CX + 10 : CX - 230, down = in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + 220 && in.down_y >= wy + 96 && in.down_y < wy + 144;
    GROUP(0, 14 * (1 - win_item(1 + b)), sink(key_of(47, b, 2), down), bx + 110, wy + 120, win_item(1 + b));
    rrect(bx, wy + 96, 220, 48, 24, b ? SURF2 : bad);
    text_center(bx + 110, wy + 127, TEXT, 18, b ? "○ Keep them all" : "✕ Let them go");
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
