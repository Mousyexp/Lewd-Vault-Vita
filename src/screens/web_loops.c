// The Browser's videos moving on their cards. app/loops.c makes and shows them; here a little of each video is fetched for
// that: the few seconds its site made for its own cards, where it names them (some hundred KB), else a part of the video
// itself, no more of it than those pictures take (stream.h, `little`). First a second of each, the chosen card's before the
// others', then down the page: they all move soon. Then the rest of each, from where its fetch had got to. Four at once: as
// soon as something of one is here, its pictures are taken as they come. Nothing is fetched while a video is open, a
// picture's looked at or something is being saved, nor begun while the page moves or waits for its stills. A loop that's
// been made is read from the memory card from then on (not with an Untraceable vault: nothing that was browsed stays there).
//
// Where a site tells a video's tags on its own page only, that page is read first: one that's never shown doesn't move,
// and its still goes as well.
enum { WG_N = 4, WG_QUIET = 8, WG_AWAY = 30 }; // (at once; so many frames nothing has moved; and so many out of sight)
#define WG_CLIP (4ll << 20)  // (the most of a site's own few seconds, and of a video)
#define WG_VIDEO (6ll << 20)
enum { WG_NONE, WG_ASKED, WG_OVER };
enum { WG_LET, WG_NEVER, WG_LATER, WG_FAILED }; // (how it ended: let go of; it's never shown; nothing came, for the moment; nothing comes)
typedef struct {
  volatile int state;  // (the drawing thread asks, its own thread says when it's over)
  volatile int gone;   // (nobody wants any of it now ...
  volatile int cancel; //  ... or not what's coming just now: its site's few seconds can't be read)
  volatile int has[2]; // (what's come or is coming: its site's few seconds; the video itself)
  volatile int over;   // (no more of that comes, and st says how it ended)
  int st, r;
  int loop, id, kind;  // (whose it is, and its site's kind)
  uint64_t name;
  int known;           // (its page has been read before: it may be shown)
  unsigned asked, made; // (when; and when its maker began)
  LvPost p;
  char url[1200];      // (its address, just read from its page)
  char why[96];
  int on;
  pthread_cond_t cv;
} WebGet;
static WebGet wget[WG_N] = {{.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}};
static pthread_mutex_t wget_mx = PTHREAD_MUTEX_INITIALIZER;
// (those whose own page has been read, by name: that they're never shown; that they may be)
typedef struct { uint64_t name[128]; int n; } WebNames;
static WebNames wnever, wknown;
static int names_has(const WebNames *w, uint64_t name) { for (int k = 0; k < 128; k++) if (w->name[k] == name) return 1; return 0; }
static void names_add(WebNames *w, uint64_t name) { if (!names_has(w, name)) { w->name[w->n] = name; w->n = (w->n + 1) & 127; } }

static int wget_now(const WebGet *g) { return flag_get(g->has[1]) ? 2 : flag_get(g->has[0]); } // (1 its site's few seconds, 2 the video itself, 0 nothing yet)
static const char *wget_key(const WebGet *g, int which) { return which == 1 ? g->p.clip : wres_key(&g->p); }
static void wget_stop(WebGet *g, int all) { // (any thread. all: not only what's coming now)
  pthread_mutex_lock(&wget_mx);
  if (all) flag_set(g->gone, 1);
  flag_set(g->cancel, 1);
  pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
}
static void web_gets_stop(void) { for (int k = 0; k < WG_N; k++) if (flag_get(wget[k].state) == WG_ASKED && !wget[k].gone) wget_stop(&wget[k], 1); }

// ---------- its own thread ----------
static int wget_find(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err, void *u) {
  WebGet *g = u;
  if (!g->url[0]) return page_video(h, page, url, cap, cancel, err, &g->kind);
  snprintf(url, cap, "%s", g->url);
  g->url[0] = 0;
  return 0;
}
// (one of the two: as much of it as there'll be, and kept until whoever takes its pictures is done with it, or can't read it.
//  0: nothing came of it)
static int wget_one(WebGet *g, LvHttp *h, int which) {
  LvWant w = video_want(&g->p, &g->kind);
  int slot = -1, ok = 0;
  const char *err = NULL;
  pthread_mutex_lock(&wget_mx);
  flag_set(g->over, 0);
  g->cancel = g->gone;
  pthread_mutex_unlock(&wget_mx);
  if (g->gone) return 0;
  if (which == 1) { w.key = w.file = g->p.clip; w.find = NULL; w.other = NULL; w.ext = "mp4"; }
  else if (w.find) { w.find = wget_find; w.u = g; }
  w.little = which == 1 ? WG_CLIP : WG_VIDEO;
  w.taken = &g->has[which - 1]; w.enough = &g->gone;
  g->st = lv_stream_get(h, &w, &g->cancel, NULL, &slot, &err);
  if (g->st == 200) {
    ok = video_file_ok(slot, 4 * 1024, g->why, sizeof g->why);
    lv_stream_checked(slot, ok);
  } else {
    if (g->st != 206) snprintf(g->why, sizeof g->why, "%s", err && err[0] ? err : "nothing came");
    ok = slot >= 0 && lv_stream_have(slot) > 0;
  }
  g->r = ok || g->gone ? WG_LET : (g->st >= 500 || g->st == 429 || (g->st == -1 && (slot < 0 || lv_stream_passing(slot)))) ? WG_LATER : WG_FAILED;
  flag_set(g->over, 1);
  pthread_mutex_lock(&wget_mx);
  while (ok && !g->cancel && !g->gone) pthread_cond_wait(&g->cv, &wget_mx);
  pthread_mutex_unlock(&wget_mx);
  if (slot >= 0) lv_stream_keep(slot, 0);
  return ok;
}
static void wget_run(WebGet *g, LvHttp *h) {
  g->r = WG_LET;
  g->url[0] = g->why[0] = 0;
  if (paged_kind(g->kind) && !g->known) {
    const char *err = NULL;
    const int st = page_video(h, g->p.page, g->url, sizeof g->url, &g->cancel, &err, &g->kind);
    if (st) g->url[0] = 0;
    if (st == -2) { g->r = WG_NEVER; return; }
    if (st && g->gone) return;
    if (st) { g->r = lv_http_passing(h) ? WG_LATER : WG_FAILED; snprintf(g->why, sizeof g->why, "%s", err && err[0] ? err : "its page couldn't be read"); return; }
    g->known = 1;
  }
  if (g->p.clip) wget_one(g, h, 1);
  if (!g->gone) wget_one(g, h, 2);
}
static void *wget_main(void *arg) {
  WebGet *g = arg;
  pin_to_core(2); // (off the drawing thread's core)
  LvHttp *h = lv_http_new();
  lv_http_set_later(h, 1); // (whatever is watched comes first)
  for (;;) {
    pthread_mutex_lock(&wget_mx);
    while (g->state != WG_ASKED) pthread_cond_wait(&g->cv, &wget_mx);
    pthread_mutex_unlock(&wget_mx);
    if (h) wget_run(g, h);
    else { g->r = WG_LATER; h = lv_http_new(); lv_http_set_later(h, 1); }
    flag_set(g->state, WG_OVER);
  }
  return NULL;
}

// ---------- the maker's thread (loops.c) ----------
static LvVideo *web_loop_open(LoopJob *j) {
  WebGet *g = &wget[j->get];
  char path[200];
  for (int been = 0; !j->stop;) {
    const int over = flag_get(g->state) != WG_ASKED, w = wget_now(g);
    LvGrow *r = w > been ? lv_stream_few(wget_key(g, w), path, sizeof path) : NULL;
    if (r) {
      j->grow = r;
      LvVideo *v = lv_video_open_pictures(path, NULL, r, &j->stop);
      if (v && w == 2) lv_video_file_size(v, &j->vw, &j->vh);
      if (v) return v;
      been = w;
      if (w == 2 || j->stop) break;
      wget_stop(g, 0); // (the video itself, then)
      continue;
    }
    if (over) { j->why = "nothing of it came"; break; }
    sceKernelDelayThread(10000);
  }
  return NULL;
}
// (it has its pictures, or there are no more: the Wi-Fi's free for the next once this one's closed (stream.h). Broken off
//  after a second or two, they're shown and not kept: it's fetched again another time)
static void web_loop_took(LoopJob *j) {
  WebGet *g = &wget[j->get];
  const LvGrow *r = j->grow;
  const int st = flag_get(g->over) ? g->st : 0;
  j->cut = j->n < 90 && st != 200 && st != 206 && !(r && r->total > 0 && r->have >= r->total);
  pthread_mutex_lock(&wget_mx);
  flag_set(g->gone, 1);
  if (g->over) pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
}

// ---------- the drawing thread ----------
static LoopOf web_loop_of(int at) {
  const LvPost *p = &posts[at];
  return (LoopOf){post_shape(at), (float)p->duration, p->guess ? 0 : p->width, p->guess ? 0 : p->height};
}
static int web_loop_loose(int at) { return posts[at].guess == 1 || posts[at].width <= 0; }
static uint64_t web_loop_name(int at) { return lv_keep_name("web", wres_key(&posts[at]), NULL); }
static int wget_area(const LvPost *p, float than) { return !p->clip && !p->guess && (float)p->width * (float)p->height > than; }
static int web_heavy(const Loop *l, const LvPost *p) { return l->heavy || (!p->clip && (!strcmp(p->ext, "webm") || wget_area(p, 1920 * 1200))); } // (decoded by the processor: after the others)
static int web_due(const Loop *l, const LvPost *p, int at) { // (one there's something to be made of still)
  return !l->job && l->share && wstate[at] != 3 && !wget_area(p, 2600 * 1500) && (l->what == LOOP_NOT || (l->what == LOOP_BAD && l->again && (int)(frame_no - l->again) >= 0));
}
static void web_unshow(int at) { // (its still goes, too)
  Pic *q = tray_pic(&web_tray, wslot_of, at);
  if (q) tray_drop(&web_tray, q);
  wstate[at] = 3;
}
static int wget_ask(WebGet *g, const Loop *l, int at) {
  if (!g->on) {
    pthread_t th; pthread_attr_t as;
    pthread_attr_init(&as); pthread_attr_setstacksize(&as, 256 * 1024);
    g->on = pthread_create(&th, &as, wget_main, g) == 0;
    pthread_attr_destroy(&as);
    if (!g->on) return 0;
    pthread_detach(th);
  }
  const int site = posts[at].site1 > 0 && posts[at].site1 <= LV_NSITES ? posts[at].site1 - 1 : job_q.site;
  if (site == debrid_site()) return 0; // (nothing's put into an account for a preview)
  if (!post_copy(&posts[at], &g->p)) return 0;
  g->kind = site >= 0 && site < LV_NSITES ? LV_SITES[site].kind : -1;
  g->loop = (int)(l - loops); g->id = l->id; g->name = l->name;
  g->known = names_has(&wknown, l->name);
  g->gone = g->cancel = g->has[0] = g->has[1] = g->over = g->st = 0;
  g->asked = frame_no;
  pthread_mutex_lock(&wget_mx);
  g->state = WG_ASKED;
  pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
  return 1;
}
// Every frame, whatever page it is: in[] are the loops of the n video cards in sight, at[] their posts, the chosen one first
static void web_loops_run(Loop **in, const int *at, int n, int quiet) {
  LoopJob *const j = &lj[1];
  static int plain; // (what was fetched for them lies on the card: with an Untraceable vault it goes once they've all been made)
  int busy = 0, lacking = 0;
  for (int k = 0; k < n; k++) {
    if (wstate[at[k]] != 3 && names_has(&wnever, in[k]->name)) web_unshow(at[k]);
    LvPost *p = &posts[at[k]];
    if (in[k]->odd) { // (upright, and its card isn't, or the other way: the card first)
      post_sized(at[k], in[k]->vw, in[k]->vh, in[k]->odd == 1 ? 0 : 2);
      in[k]->odd = 0;
      if (p->guess == 2 || !p->guess) { if (p->own_w <= 0 && in[k]->what == LOOP_BAD) in[k]->what = LOOP_NOT; }
      continue;
    }
    if (in[k]->vw && !p->own_w && (p->guess || p->width <= 0)) { // (beside what its card's shape is by: neither that nor this preview is made anew for it)
      pthread_mutex_lock(&wmx);
      p->own_w = (short)in[k]->vw; p->own_h = (short)in[k]->vh; p->told = now_at();
      pthread_mutex_unlock(&wmx);
    }
    lacking += in[k]->have < LOOP_LEAST && in[k]->what != LOOP_KEPT && (in[k]->job || web_due(in[k], &posts[at[k]], at[k]));
  }
  for (int k = 0; k < WG_N; k++) {
    WebGet *g = &wget[k];
    const int st = flag_get(g->state), mine = loops[g->loop].id == g->id;
    Loop *l = &loops[g->loop];
    if (st == WG_NONE) continue;
    busy = plain = 1;
    if (j->state != LJ_NONE && j->get == k) { // (its pictures are being taken)
      const int slow = !j->have && frame_no - g->made > 1500;
      if (st == WG_ASKED && !j->stop && (slow || (drawn_no - l->seen > WG_AWAY && flag_get(j->have) * 2 < l->guess))) {
        j->stop = 1;
        wget_stop(g, 1);
        if (slow && mine) loop_failed(l, 1);
      }
      continue;
    }
    if (st == WG_OVER) {
      if (g->r == WG_NEVER) names_add(&wnever, g->name); else if (g->known) names_add(&wknown, g->name);
      if (mine && g->r != WG_LET && l->what != LOOP_BAD) { loop_why = NULL; loop_failed(l, g->r != WG_LATER); if (g->r == WG_NEVER) l->again = 0; }
      if (g->r > WG_NEVER) LOG("loops: %s: %s\n", wres_key(&g->p), g->why);
      lv_post_let(&g->p);
      g->state = WG_NONE;
      continue;
    }
    if (!g->gone && (!mine || l->dead || drawn_no - l->seen > WG_AWAY || l->what == LOOP_KEPT || l->what == LOOP_ALL || l->what == LOOP_BAD)) wget_stop(g, 1);
  }
  if (plain && !busy && (!n || quiet > 60)) { plain = 0; plain_wipe_ask(); }
  if (!n || quiet <= WG_QUIET || (j->state == LJ_NONE && lv_video_any())) return; // (one that was watched is closing still)
  // (for who makes them: the one asked for first of which there's something here)
  if (j->state == LJ_NONE && heap_room(12u << 20)) {
    int best = -1, who = -1;
    for (int k = 0; k < WG_N; k++) {
      const WebGet *g = &wget[k];
      const int w = wget_now(g);
      if (flag_get(g->state) != WG_ASKED || g->gone || !w || (best >= 0 && (int)(g->asked - wget[best].asked) >= 0) || !lv_stream_few(wget_key(g, w), NULL, 0)) continue;
      for (int q = 0; q < n; q++) if (in[q] == &loops[g->loop] && in[q]->id == g->id && in[q]->share) { best = k; who = q; }
    }
    if (best >= 0 && leaf_for(in[who], 0) != LEAF_SOON) {
      Loop *l = in[who];
      const int first = lacking > 1 && l->have < LOOP_LEAST && l->guess > 2 * LOOP_FIRST;
      if (loop_ask(1, first ? LJ_FIRST : LJ_MAKE, l, at[who], l->cw, l->ch, best)) wget[best].made = frame_no;
    }
  }
  if (!online_now() || saving || save_inflight || !heap_room(16u << 20)) return;
  for (int k = 0; k < WG_N; k++) {
    int best = -1, rank = 9;
    if (wget[k].state != WG_NONE) continue;
    for (int q = 0; q < n; q++) {
      const Loop *l = in[q];
      if (l->what == LOOP_NEW) return; // (what's kept first)
      if (!web_due(l, &posts[at[q]], at[q])) continue;
      int been = 0;
      for (int o = 0; o < WG_N; o++) been |= wget[o].state != WG_NONE && wget[o].id == l->id;
      const int r = web_heavy(l, &posts[at[q]]) + (l->what == LOOP_BAD ? 4 : 2 * (l->have >= LOOP_LEAST));
      if (!been && r < rank) { rank = r; best = q; }
    }
    if (best < 0 || !wget_ask(&wget[k], in[best], at[best])) return;
  }
}
