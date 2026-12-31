// The Browser's videos moving on their cards. app/loops.c makes and shows them; here a little of each video is fetched for
// that: the few seconds its site made for its own cards, where it names them (some hundred KB), else a part of the video
// itself, no more of it than those pictures take.
//
// Two ways. The quick one (media/heads.h): the first KB of each, in memory, eight at a time, asked for as soon as the stills in
// sight are on their way: the cards in sight get their first moment, then the next ones (they move when they're scrolled to),
// then the rest of a site's own few seconds comes, and the whole preview is made from that. The other way, through a file on
// the memory card (stream.h, `little`), four at once: the whole preview of a video whose site has no such few seconds, and
// whatever the first way can't read. Nothing is fetched while a video is open, a picture's looked at or something is being
// saved. A loop that's been made is read from the memory card from then on (not with an Untraceable vault: nothing that was
// browsed stays there).
//
// Where a site tells a video's tags on its own page only, that page decides: it's read along with the first KB, nothing of the
// video is shown before it's said that it may be, and one that's never shown doesn't move, and its still goes as well.
enum { WG_N = 4, WG_QUIET = 8, WG_AWAY = 30 }; // (at once; so many frames nothing has moved; and so many out of sight)
#define WG_CLIP (4ll << 20)  // (the most of a site's own few seconds, and of a video)
#define WG_VIDEO (6ll << 20)
enum { WG_HEAD = 100, HEAD_CLIP = 48 << 10, HEAD_VIDEO = 160 << 10, HEAD_MOST = 1500 << 10 }; // (a maker's fetch from there on: a head's place; the first KB, of a site's own few seconds and of a video; and the longest of those that's had in memory whole)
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
  char small[700];     // (its smaller copy, for these pictures only: kept by this name, not by the one it's watched by. "": there's none)
  char why[96];
  Threads th;
  pthread_cond_t cv;
} WebGet;
static WebGet wget[WG_N] = {{.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}, {.cv = PTHREAD_COND_INITIALIZER}};
static pthread_mutex_t wget_mx = PTHREAD_MUTEX_INITIALIZER;
// (those whose own page has been read, by name: that they're never shown; that they may be)
typedef struct { uint64_t name[128]; int n; } WebNames;
static WebNames wnever, wknown, wspoilt; // (and those the quick way made nothing of)
static int names_has(const WebNames *w, uint64_t name) { for (int k = 0; k < 128; k++) if (w->name[k] == name) return 1; return 0; }
static void names_add(WebNames *w, uint64_t name) { if (!names_has(w, name)) { w->name[w->n] = name; w->n = (w->n + 1) & 127; } }

static int wget_now(const WebGet *g) { return flag_get(g->has[1]) ? 2 : flag_get(g->has[0]); } // (1 its site's few seconds, 2 the video itself, 0 nothing yet)
static const char *wget_key(const WebGet *g, int which) { return which == 1 ? g->p.clip : g->small[0] ? g->small : wres_key(&g->p); }
static void wget_stop(WebGet *g, int all) { // (any thread. all: not only what's coming now)
  pthread_mutex_lock(&wget_mx);
  if (all) flag_set(g->gone, 1);
  flag_set(g->cancel, 1);
  pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
}
static void web_gets_stop(void) {
  lv_heads_stop(2);
  for (int k = 0; k < WG_N; k++) if (flag_get(wget[k].state) == WG_ASKED && !wget[k].gone) wget_stop(&wget[k], 1);
}

// ---------- its own thread ----------
// (as page_video, but the smallest of its files: a card's pictures are a fifth of the screen high at most, and it's a
//  third of the 720p one's size)
static int page_few(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err, int kind) {
  uint8_t *b = NULL;
  size_t n = 0;
  if (kind != BK_KVS && kind != BK_HMOON && kind != BK_R34X && kind != BK_EPORN) return page_video(h, page, url, cap, cancel, err, &kind);
  char ask[600];
  const int r = lv_http_get(h, lv_page_ask(page, ask, sizeof ask), &b, &n, 3u << 20, cancel, NULL, err) == 200 && b ? head_judge(kind, (char *)b, url, cap, NULL) : -1;
  if (r && b && lv_page_asks((char *)b)) *err = "The site is asking for a browser check";
  free(b);
  return r;
}
static int wget_find(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err, void *u) {
  WebGet *g = u;
  if (!g->url[0]) return page_few(h, page, url, cap, cancel, err, g->kind);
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
  else {
    w.key = wget_key(g, 2);
    if (w.find) { w.find = wget_find; w.u = g; } else if (g->small[0]) w.file = g->small;
  }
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
  g->why[0] = 0;
  if (paged_kind(g->kind) && !g->known) {
    const char *err = NULL;
    const int st = page_few(h, g->p.page, g->url, sizeof g->url, &g->cancel, &err, g->kind);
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

// ---------- the quick way's threads ----------
static uint8_t head_own[LV_HEADS]; // (it's the video itself, not its site's few seconds)
static int head_judge(int kind, const char *html, char *url, size_t cap, int *size) { // (what page_video says of it, its smallest file)
  int nev = 0;
  const int r = lv_page_video(kind, html, url, cap, &nev, 1);
  if (r == 0 && size && !lv_page_size(html, &size[0], &size[1])) size[0] = size[1] = 0;
  return nev ? -2 : r == 0 ? 0 : -1;
}
static void *head_main(void *arg) { pin_to_core(1); lv_heads_main(NULL); return arg; }

// ---------- the maker's thread (loops.c) ----------
// (an upright video whose site's few seconds of it lie down: those are its middle, cut out of it: Rule34Video, four of five.
//  On its card that was a piece of a piece, twice as large as the still: the video itself is taken, then)
static int clip_cuts(const LoopJob *j, const LvVideo *v) { return !j->loose && j->cw * 11 < j->ch * 10 && lv_video_width(v) * 10 > lv_video_height(v) * 11; }
static void true_size(LoopJob *j, const LvVideo *v) { if (!lv_video_file_size(v, &j->vw, &j->vh)) { j->vw = lv_video_width(v); j->vh = lv_video_height(v); } }
static LvVideo *web_loop_open(LoopJob *j) {
  if (j->get >= WG_HEAD) {
    j->grow = lv_head_grow(j->get - WG_HEAD);
    LvVideo *v = lv_video_open_pictures("", NULL, j->grow, &j->stop);
    if (v && head_own[j->get - WG_HEAD]) true_size(j, v);
    else if (v && clip_cuts(j, v)) { lv_video_close(v); j->odd = 3; j->why = "its site's few seconds are a piece of it"; return NULL; }
    return v;
  }
  WebGet *g = &wget[j->get];
  char path[200];
  for (int been = 0; !j->stop;) {
    const int over = flag_get(g->state) != WG_ASKED, w = wget_now(g);
    LvGrow *r = w > been ? lv_stream_few(wget_key(g, w), path, sizeof path) : NULL;
    if (r) {
      j->grow = r;
      LvVideo *v = lv_video_open_pictures(path, NULL, r, &j->stop);
      if (v && w == 2) true_size(j, v);
      else if (v && clip_cuts(j, v)) { lv_video_close(v); v = NULL; }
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
  if (j->get >= WG_HEAD) { j->cut = j->n < 90 && !j->grow->done; return; }
  WebGet *g = &wget[j->get];
  const LvGrow *r = j->grow;
  const int st = flag_get(g->over) ? g->st : 0;
  j->cut = j->n < 90 && st != 200 && st != 206 && !(r && r->total > 0 && r->have >= r->total);
  pthread_mutex_lock(&wget_mx);
  flag_set(g->gone, 1);
  if (g->over) pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
}

static int web_loop_spoilt(LoopJob *j) {
  if (j->get < WG_HEAD) return 0;
  if (j->odd == 3) return 1; // (nothing's wrong with that way: the video itself, by it)
  LOG("heads: %016llx: %s\n", (unsigned long long)j->name, j->why);
  lv_head_spoilt(j->get - WG_HEAD);
  return 1;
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
static int web_site_of(const LvPost *p) { return p->site1 > 0 && p->site1 <= LV_NSITES ? p->site1 - 1 : job_q.site; }
static int web_known(const LvPost *p, int kind, uint64_t name) { return names_has(&wknown, name) || (kind == BK_R34X && p->tags && p->tags[0]); } // (whether it may be shown: its page has said so, or its list its tags)
static int wget_ask(WebGet *g, const Loop *l, int at) {
  if (g->th.state != 2) { g->th.what = wget_main; g->th.with = g; g->th.many = 1; g->th.kb = 256; threads_begin(&g->th); return 0; } // (on its way: asked again in a moment)
  const int site = web_site_of(&posts[at]), head = lv_head_find(l->name);
  if (site == debrid_site()) return 0; // (nothing's put into an account for a preview)
  if (!post_copy(&posts[at], &g->p)) return 0;
  g->kind = site >= 0 && site < LV_NSITES ? LV_SITES[site].kind : -1;
  g->loop = (int)(l - loops); g->id = l->id; g->name = l->name;
  g->known = web_known(&posts[at], g->kind, l->name);
  snprintf(g->url, sizeof g->url, "%s", head >= 0 && !g->p.clip ? lv_head_url(head) : ""); // (its page was read for its first moment)
  g->small[0] = 0; // (HentaiCity's 480p; and what's read from its page: page_few)
  if (g->kind == BK_KVS || g->kind == BK_HMOON) snprintf(g->small, sizeof g->small, "few:%s", wres_key(&g->p));
  else if (lv_video_few(g->p.file, g->small, sizeof g->small)) g->small[0] = 0;
  g->gone = g->cancel = g->has[0] = g->has[1] = g->over = g->st = 0;
  g->asked = frame_no;
  pthread_mutex_lock(&wget_mx);
  g->state = WG_ASKED;
  pthread_cond_signal(&g->cv);
  pthread_mutex_unlock(&wget_mx);
  return 1;
}
// Whether the quick way is this one's: what it's asked for, then
static int head_for(const LvPost *p, uint64_t name, LvHeadWant *w) {
  const int site = web_site_of(p), kind = site >= 0 && site < LV_NSITES ? LV_SITES[site].kind : -1, paged = paged_kind(kind);
  // (nothing's put into an account for a preview; and one page of a video, not three: hmama_video)
  if (kind == BK_DEBRID || kind == BK_HMAMA || kind == BK_JAVGG || kind < 0 || names_has(&wspoilt, name)) return 0;
  if (!p->clip && p->file && lv_hls_is(p->file)) return 0; // (it comes in pieces, a few MB each: no preview's worth that)
  if (!p->clip && (strcmp(p->ext, "mp4") || (!paged && (!p->file || strncmp(p->file, "http", 4))))) return 0;
  if (paged && (!p->page || strncmp(p->page, "http", 4))) return 0;
  static char few[700];
  const char *const file = lv_video_few(p->file, few, sizeof few) == 0 ? few : p->file;
  static char ask[600]; // (its page, or what says what's in it. lv_head_ask makes its own copy)
  *w = (LvHeadWant){.name = name, .page = p->page ? lv_page_ask(p->page, ask, sizeof ask) : NULL, .read = paged && (!p->clip || !web_known(p, kind, name)), .kind = kind, .file = p->clip ? p->clip : paged ? NULL : file,
                    .first = p->clip ? HEAD_CLIP : HEAD_VIDEO, .most = p->clip ? HEAD_MOST : 0};
  return 1;
}
static unsigned head_at[LV_HEADS]; // (when each was last wanted)
static void web_clip_let(LvPost *p) { // (its site's few seconds of it aren't for its card: the video itself is, everywhere here)
  pthread_mutex_lock(&wmx);
  free(p->clip); p->clip = NULL;
  pthread_mutex_unlock(&wmx);
}
static int web_upright(const LvPost *p) { return p->guess != 1 && p->width > 0 && p->width * 11 < p->height * 10; }
// The quick way: in[0..n) are the loops of the cards in sight, those up to `all` the next cards'. go: it may go on. How many
// of them wait for their first moment to come that way
static int web_heads_run(Loop **in, const int *at, int n, int all, int go) {
  LoopJob *const j = &lj[1];
  const int by = j->state != LJ_NONE && j->get >= WG_HEAD ? j->get - WG_HEAD : -1; // (the one its pictures are being taken of)
  // (one that is watched, not the maker's own: that let go of everything here with each preview it made)
  lv_heads_stop(j->state == LJ_NONE && lv_video_any() ? 2 : go && online_now() && !saving && !save_inflight ? 0 : 1);
  int best = -1, who = -1, rank = 999, lacking = 0, asked = 0, waits = 0;
  for (int k = 0; k < all; k++) {
    Loop *l = in[k];
    LvPost *p = &posts[at[k]];
    LvHeadWant w;
    int s = lv_head_find(l->name), pw = 0, ph = 0;
    if (s >= 0 && p->guess && lv_head_size(s, &pw, &ph)) post_sized(at[k], pw, ph, 0); // (its page says how big it is)
    if (p->clip && !l->job && web_upright(p)) { const int site = web_site_of(p), kind = site >= 0 && site < LV_NSITES ? LV_SITES[site].kind : -1; if (kind == BK_KVS || kind == BK_HMOON) web_clip_let(p); }
    if (s >= 0 && s != by && !p->clip && !head_own[s]) { lv_head_drop(s); continue; } // (its site's few seconds: not wanted any more)
    if (s >= 0 && lv_head_may(s) == LV_HEAD_NEVER) names_add(&wnever, l->name);
    if (s >= 0 && lv_head_may(s) == LV_HEAD_MAY && p->page) names_add(&wknown, l->name);
    if (names_has(&wnever, l->name)) { if (wstate[at[k]] != 3) web_unshow(at[k]); continue; }
    const int brief = l->have < LOOP_LEAST;
    if (s >= 0 && s == by && l->job) { head_at[s] = drawn_no; lacking += k < n && brief; waits += brief; continue; }
    if (l->job || !l->share || l->what != LOOP_NOT || l->odd || !web_due(l, p, at[k]) || (k >= n && !brief)) continue;
    if (!brief && !p->clip) continue; // (all of a video: the other way)
    lacking += k < n && brief;
    if (s < 0) {
      if (!head_for(p, l->name, &w)) continue;
      waits += brief;
      if (!go || asked == 6 || !online_now() || !heap_room(16u << 20) || (s = lv_head_ask(&w, k)) < 0) continue;
      head_own[s] = !p->clip;
      asked++; // (some with each frame)
    } else waits += brief;
    const int ready = lv_head_ready(s);
    if (lv_head_bad(s) || (!brief && ready && lv_head_long(s))) { names_add(&wspoilt, l->name); waits -= brief; continue; }
    lv_head_wanted(s, k, k < n && p->clip);
    head_at[s] = drawn_no;
    if (lv_head_may(s) != LV_HEAD_MAY || !ready || (!brief && ready != 2)) continue;
    // (the first moments of those in sight, all of the chosen one, the next ones' first moments, all of the others)
    const int r = (brief ? k < n ? 0 : 200 : k ? 300 : 100) + k;
    if (r < rank) { rank = r; best = s; who = k; }
  }
  for (int s = 0; s < LV_HEADS; s++) if (s != by && drawn_no - head_at[s] > 30) lv_head_drop(s);
  if (by >= 0 && flag_get(j->state) == LJ_ASKED && !j->stop) {
    const Loop *l = &loops[j->loop];
    // (out of sight, or one that has nothing yet waits for the rest of one that moves already: from the start again later, it's all in memory)
    if (flag_get(j->have) * 2 < l->guess && ((drawn_no - l->seen > 30 && j->what != LJ_FIRST) || (j->what == LJ_MAKE && rank < 100))) j->stop = 1;
  }
  if (best >= 0 && go && j->state == LJ_ASKED && j->loop < 0) j->stop = 1; // (it's at one that was saved: that waits, what's in sight is first)
  if (best < 0 || !go || j->state != LJ_NONE || lv_video_any() || !heap_room(12u << 20)) return waits;
  Loop *l = in[who];
  if (leaf_for(l, 0) == LEAF_SOON) return waits;
  const int brief = l->have < LOOP_LEAST, whole = lv_head_ready(best) == 2 && who < n && (!brief || lacking < 2 || l->guess <= 2 * LOOP_FIRST);
  loop_ask(1, whole ? LJ_MAKE : LJ_FIRST, l, at[who], l->cw, l->ch, WG_HEAD + best);
  return waits;
}
static int web_quick(const Loop *l, const LvPost *p) { // (what this one lacks comes that way)
  LvHeadWant w;
  return l->what == LOOP_NOT && (l->have < LOOP_LEAST || p->clip) && head_for(p, l->name, &w);
}
// Every frame, whatever page it is: in[] are the loops of the n video cards in sight, at[] their posts, the chosen one first,
// and up to `all` those of the next cards
static void web_loops_run(Loop **in, const int *at, int n, int all, int quiet, int go) {
  LoopJob *const j = &lj[1];
  const int waits = web_heads_run(in, at, n, all, go);
  static int plain; // (what was fetched for them lies on the card: with an Untraceable vault it goes once they've all been made)
  int busy = 0, lacking = 0;
  for (int k = 0; k < all; k++) {
    if (k >= n && at[k] < at[0]) continue; // (above those in sight: nothing they stand on changes)
    if (wstate[at[k]] != 3 && names_has(&wnever, in[k]->name)) web_unshow(at[k]);
    LvPost *p = &posts[at[k]];
    if (in[k]->odd == 3) { web_clip_let(p); in[k]->odd = 0; continue; }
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
    lacking += k < n && in[k]->have < LOOP_LEAST && in[k]->what != LOOP_KEPT && (in[k]->job || web_due(in[k], &posts[at[k]], at[k]));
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
  if (waits || !online_now() || saving || save_inflight || !heap_room(16u << 20)) return; // (first moments first)
  for (int k = 0; k < WG_N; k++) {
    int best = -1, rank = 9;
    if (wget[k].state != WG_NONE) continue;
    for (int q = 0; q < n; q++) {
      const Loop *l = in[q];
      if (l->what == LOOP_NEW) return; // (what's kept first)
      if (!web_due(l, &posts[at[q]], at[q]) || web_quick(l, &posts[at[q]])) continue;
      int been = 0;
      for (int o = 0; o < WG_N; o++) been |= wget[o].state != WG_NONE && wget[o].id == l->id;
      const int r = web_heavy(l, &posts[at[q]]) + (l->what == LOOP_BAD ? 4 : 2 * (l->have >= LOOP_LEAST));
      if (!been && r < rank) { rank = r; best = q; }
    }
    if (best < 0 || !wget_ask(&wget[k], in[best], at[best])) return;
  }
}
