// The pictures the pages ask for by address: the Browser's previews, the cards of the videos' page, the
// favourites', the comics' covers. Two threads for all of them, each with up to three on their way at
// once, that make them as big as they're drawn. (Every page had threads of its own, seven in all, and each
// of those fetched one, decoded it and only then asked for the next.) What a page wants, and what
// becomes of it, is the page's own (NetPics). Compiled inside main.c.

typedef struct NetPics NetPics;
#define LV_OWN "https://own.invalid/" // (a picture the app has made itself, asked for like any other. Nothing of it is on the network: own_put)
typedef struct {
  char *url;            // (malloc'd)
  int w, h;             // (as big as it's drawn: decode_exact)
  int shape, iw, ih;    // (its own shape's wanted, whatever w x h says: as high, and as wide as that makes it; 2: with what's at its sides. And what it was, 0: not known)
  int least, most;      // (that wide at least, and at most; 0: as clamp_aspect has it)
  int kind, a, b, c, gen; // (the page's own: which one it is)
  int uw, uh, up;       // (uw not 0: a wide one is meant. If what comes is higher than it's wide, up is 1 and it's made as big as that)
  int fw, fh, flat;     // (fw not 0: an upright one is meant. If what comes is wider than it's high, flat is 1, and with fw above 0 it's made as big as that)
  int mark;             // (a name's logo: trimmed to its letters, as large as fits into w x h: media/mark.h)
  size_t cap;           // (no more bytes of it than that; 0: 4 MB)
  int keep;             // (only onto the card, for when it's wanted: far)
  const NetPics *of;
  volatile int cancel;
  int tries;
  int slow;             // (nothing came of it for 6 seconds the last time: its place is given longer now)
  int page;             // (what's on its way is a page that names the picture: LV_WIDE_OF, LV_LOGO_OF. 2: that picture now. TMDB_1 on: where a look-up there has got to)
  uint64_t at;          // (when it was asked for; one that's to be asked for again: when)
} PicAsk;
struct NetPics {
  int (*next)(PicAsk *p);                // the next it wants: 1 and all of the above but the last four, 0: nothing for now
  void (*here)(PicAsk *p, LvPixels *px); // here (px->rgba is the page's now), or not to be had (NULL)
  int (*wanted)(const PicAsk *p);        // whether it's still what the page is after
  int (*warm)(int me, char *url, size_t cap); // (or NULL) 1, once for each thread, when a list is on its way: pics_from where its pictures will be
  const LvReq *rq;                       // (or NULL: what's said along with it)
  int (*far)(PicAsk *p);                 // (or NULL) one that may be wanted later, its address alone: it's fetched onto the card, two at a time, while nothing that's wanted now is on its way
  int (*make)(PicAsk *p, LvPixels *px);  // (or NULL) for what's nobody's picture but made here, by its address: 1 it was one of those, and px what came of it
};
static int by_tmdb(const char *url) { return !strncmp(url, LV_TMDB, sizeof LV_TMDB - 1); } // (a logo that's looked up: core/tmdb.h)
static int names_pic(const char *url) { return by_tmdb(url) || strstr(url, LV_WIDE_OF) || strstr(url, LV_LOGO_OF); } // (a page that names it, not the picture itself)

// ----- their copies on the card (PREVIEWS: pictures.c), a file per address (its hash). Not for an
//       Untraceable vault: nothing of what was browsed is left on the card plain -----
static void pv_path(const char *url, char *out, size_t cap) { lv_keep_path(&PREVIEWS, lv_keep_name(url, NULL, NULL), NULL, out, cap); }
static int pv_cache_get(const char *url, uint8_t **b, size_t *n) {
  if (no_traces || !url[0]) return 0;
  char p[200]; pv_path(url, p, sizeof p);
  SceUID fd = sceIoOpen(p, SCE_O_RDONLY, 0);
  if (fd < 0) return 0;
  SceOff len = sceIoLseek(fd, 0, SCE_SEEK_END);
  sceIoLseek(fd, 0, SCE_SEEK_SET);
  uint8_t *d = len > 0 && len < (4 << 20) ? malloc((size_t)len + 1) : NULL;
  int ok = d && sceIoRead(fd, d, (SceSize)len) == (int)len;
  sceIoClose(fd);
  if (!ok) { free(d); return 0; }
  d[len] = 0; *b = d; *n = (size_t)len;
  return 1;
}
static void pv_cache_put(const char *url, const uint8_t *b, size_t n) {
  if (no_traces || !url[0] || n < 64 || n > (1 << 20)) return;
  char p[200], t[210]; pv_path(url, p, sizeof p);
  snprintf(t, sizeof t, "%s.%u", p, (unsigned)sceKernelGetThreadId());
  SceUID fd = sceIoOpen(t, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd < 0) { lv_keep_folder(&PREVIEWS, lv_keep_name(url, NULL, NULL)); fd = sceIoOpen(t, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666); }
  if (fd < 0) return;
  int ok = sceIoWrite(fd, b, (SceSize)n) == (int)n;
  sceIoClose(fd);
  if (!ok || sceIoRename(t, p) < 0) sceIoRemove(t); // (written whole, then put in place: never half a file)
}

// ----- a logo looked up at The Movie Database, by the key of whoever uses the app -----
// The app's own (LV_OWN): the last few in memory, and on the card like the others
static struct { uint64_t key; uint8_t *b; size_t n; unsigned used; } own_pics[24];
static unsigned own_no;
static pthread_mutex_t own_mx = PTHREAD_MUTEX_INITIALIZER;
static int is_own(const char *url) { return !strncmp(url, LV_OWN, sizeof LV_OWN - 1); }
static void own_put(const char *url, uint8_t *b, size_t n) { // (b: a JPEG's bytes, kept or let go of here. Not on the drawing thread: it goes onto the card)
  pv_cache_put(url, b, n);
  const uint64_t key = addr_key(url);
  pthread_mutex_lock(&own_mx);
  int k = 0;
  for (int i = 0; i < COUNT(own_pics); i++) { if (own_pics[i].b && own_pics[i].key == key) { k = i; break; } if (own_pics[k].b && (!own_pics[i].b || own_pics[i].used < own_pics[k].used)) k = i; }
  uint8_t *was = own_pics[k].b;
  own_pics[k] = (typeof(own_pics[0])){key, b, n, ++own_no};
  pthread_mutex_unlock(&own_mx);
  free(was);
}
static int own_get(const char *url, uint8_t **b, size_t *n) {
  const uint64_t key = addr_key(url);
  int got = 0;
  pthread_mutex_lock(&own_mx);
  for (int i = 0; i < COUNT(own_pics) && !got; i++) if (own_pics[i].b && own_pics[i].key == key && (*b = malloc(own_pics[i].n + 1))) { memcpy(*b, own_pics[i].b, own_pics[i].n); (*b)[*n = own_pics[i].n] = 0; own_pics[i].used = ++own_no; got = 1; }
  pthread_mutex_unlock(&own_mx);
  return got || pv_cache_get(url, b, n);
}
static char tmdb_key[LV_TMDB_KEY]; // ("": none, nothing's asked there. screens/tmdb_ui.c)
static volatile int tmdb_bad;      // (it turned the key down: nothing more's asked with it)
static pthread_mutex_t tkmx = PTHREAD_MUTEX_INITIALIZER;
static unsigned tmdb_ver; // (one more when it's another, or it's found not to be taken: the drawing thread's, as is its text)
static int tmdb_on(void) { return tmdb_key[0] && !flag_get(tmdb_bad); }
enum { TMDB_1 = 11, TMDB_2, TMDB_PICS }; // (searched for by its first name, by its second; what logos it has)
static int tmdb_ask(LvMany *m, PicAsk *q, const char *path) {
  char key[LV_TMDB_KEY], url[900], auth[LV_TMDB_KEY + 32];
  const char *hd[2] = {auth, NULL};
  pthread_mutex_lock(&tkmx);
  snprintf(key, sizeof key, "%s", tmdb_bad ? "" : tmdb_key);
  pthread_mutex_unlock(&tkmx);
  int ok = 0;
  if (key[0]) {
    lv_tmdb_url(path, key, url, sizeof url); lv_tmdb_auth(key, auth, sizeof auth);
    const LvReq rq = {.headers = auth[0] ? hd : NULL};
    ok = lv_many_req(m, url, NULL, &rq, NULL, 2u << 20, &q->cancel, q);
    memset(url, 0, sizeof url); memset(auth, 0, sizeof auth);
  }
  memset(key, 0, sizeof key);
  return ok;
}
// (that it has none is kept for a month, where the logo would be: "none <the day>", as long as a kept picture has to be)
static int tmdb_today(void) { return (int)(time(NULL) / 86400); }
static uintptr_t tmdb_nones[128]; static unsigned ntmdb_nones; // (and while the app runs, where nothing's kept: under tkmx)
static void tmdb_none(const char *url) {
  char l[65];
  pthread_mutex_lock(&tkmx);
  tmdb_nones[ntmdb_nones++ % COUNT(tmdb_nones)] = addr_key(url);
  pthread_mutex_unlock(&tkmx);
  snprintf(l, sizeof l, "none %-59d", tmdb_today()); pv_cache_put(url, (const uint8_t *)l, 64);
}
static int tmdb_known_none(const char *url) {
  const uintptr_t key = addr_key(url);
  int is = 0;
  pthread_mutex_lock(&tkmx);
  for (int k = 0; k < COUNT(tmdb_nones) && !is; k++) is = tmdb_nones[k] == key;
  pthread_mutex_unlock(&tkmx);
  return is;
}
static int tmdb_was_none(const uint8_t *b, size_t n) { if (n != 64 || memcmp(b, "none ", 5)) return 0; const int d = tmdb_today() - atoi((const char *)b + 5); return d >= 0 && d < 30; }
// What's come for one of those: asked further (1), or the logo's address (2, in pic), or there's none (0), or what went wrong (its status, below 0 or from 300 up)
static int tmdb_next(LvMany *m, PicAsk *q, const LvGot *g, char *pic, size_t cap) {
  char path[600];
  if (g->st == 401 || g->st == 403) { flag_set(tmdb_bad, 1); return 404; }
  if (g->st != 200 || !g->b) return g->st == 200 ? -1 : g->st ? g->st : -1;
  if (q->page == TMDB_PICS) return lv_tmdb_logo((const char *)g->b, g->n, pic, cap) ? 2 : 0;
  if (lv_tmdb_pick((const char *)g->b, g->n, q->url, path, sizeof path)) q->page = TMDB_PICS;
  else if (q->page == TMDB_1 && lv_tmdb_search(q->url, 1, path, sizeof path)) q->page = TMDB_2;
  else return 0;
  return tmdb_ask(m, q, path) ? 1 : -1;
}

// ----- the threads -----
enum { NP_THREADS = 2, NP_AT_ONCE = 3, NP_PAGES = 4, NP_LATE = 32 };
static const NetPics *np_page[NP_PAGES];
static volatile int np_pages, np_front; // (np_front: whose page asked last, the one on screen: served first)
static volatile unsigned np_asked;    // (one more with each np_wake)
static pthread_mutex_t np_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t np_cv = PTHREAD_COND_INITIALIZER;
static PicAsk np_late[NP_LATE];       // (those the network let down: asked for again when it's time)
static int np_nlate;
static pthread_mutex_t np_late_mx = PTHREAD_MUTEX_INITIALIZER;

// It wants something (any thread, its own lock held or not)
static void np_wake(const NetPics *page) {
  pthread_mutex_lock(&np_mx);
  for (int k = 0; k < np_pages; k++) if (np_page[k] == page) np_front = k;
  np_asked++;
  pthread_cond_broadcast(&np_cv);
  pthread_mutex_unlock(&np_mx);
}
// Where a source's pictures come from, as its last list said (from: the page's own number for the source).
// While its next list is on its way, the connection to there is made already.
static struct { int from; char url[600]; } np_from[8];
static int np_nfrom;
static void pics_seen(int from, const char *url) {
  if (!url || strncmp(url, "http", 4) || strlen(url) >= sizeof np_from[0].url) return;
  pthread_mutex_lock(&np_mx);
  int k = 0;
  while (k < 8 && !(np_from[k].url[0] && np_from[k].from == from)) k++;
  if (k == 8) { k = np_nfrom; np_nfrom = (np_nfrom + 1) & 7; }
  np_from[k].from = from;
  snprintf(np_from[k].url, sizeof np_from[k].url, "%s", url);
  pthread_mutex_unlock(&np_mx);
}
static int pics_from(int from, char *url, size_t cap) {
  int got = 0;
  pthread_mutex_lock(&np_mx);
  for (int k = 0; k < 8 && !got; k++) if (np_from[k].url[0] && np_from[k].from == from) { snprintf(url, cap, "%s", np_from[k].url); got = 1; }
  pthread_mutex_unlock(&np_mx);
  return got;
}

// (how long none has been on its way, in milliseconds: what can wait goes by it, the JAV films' pages above all)
static volatile unsigned np_last;
static unsigned ms_now(void) { return (unsigned)(sceKernelGetProcessTimeWide() / 1000); }
static void np_busy(void) { np_last = ms_now(); }
static unsigned np_quiet(void) { return ms_now() - np_last; }
static void np_over(PicAsk *p, LvPixels *px) { if (p->keep) free(px->rgba); else p->of->here(p, px); free(p->url); memset(p, 0, sizeof *p); }
// The shapes of previews seen, by their address: the favourites and the lists keep none of their own. (the drawing
// thread's)
static struct { uintptr_t key; float a; } shapes[1024];
static float shape_of(const char *url) { // (0: not seen yet)
  const uintptr_t key = url && url[0] ? addr_key(url) : 0;
  for (int k = 0; key && k < 4; k++) if (shapes[(key + k) & 1023].key == key) return shapes[(key + k) & 1023].a;
  return 0;
}
static void shape_seen(const char *url, float a) {
  static unsigned turn;
  const uintptr_t key = url && url[0] ? addr_key(url) : 0;
  if (!key || !(a > 0)) return;
  int to = -1;
  for (int k = 0; k < 4; k++) { const uintptr_t is = shapes[(key + k) & 1023].key; if (is == key) { to = k; break; } if (!is && to < 0) to = k; }
  if (to < 0) to = turn++ & 3;
  shapes[(key + to) & 1023].key = key; shapes[(key + to) & 1023].a = a;
}
// A portrait video's preview is often a landscape picture, with the video in its middle and black, or the same picture
// blurred, at its sides. How many columns at each side aren't the video's: 0, it's all of it. Told by both sides
// being as wide, reaching all the way down, and either black or far smoother than the middle, up to a sharp edge.
static int side_bars(const LvPixels *px) {
  enum { MOST = 640 };
  const int w = px->w, h = px->h;
  static const int R = 2;
  int dark[MOST], rough[MOST], edge[MOST];
  if (w < 64 || h < 48 || w > MOST || w * 10 < h * 11) return 0;
#define LUM(x, y) (px->rgba[((size_t)(y) * w + (x)) * 4] * 2 + px->rgba[((size_t)(y) * w + (x)) * 4 + 1] * 5 + px->rgba[((size_t)(y) * w + (x)) * 4 + 2])
  for (int x = 0; x < w; x++) {
    int most = 0, sum = 0, step = 0, n = 0;
    for (int y = R; y + R < h; y += 2, n++) {
      const int l = LUM(x, y);
      if (l > most) most = l;
      sum += abs(LUM(x, y + 1) - LUM(x, y - 1));
      if (x) step += abs(l - LUM(x - 1, y));
    }
    dark[x] = most; rough[x] = sum / n; edge[x] = x ? step / n : 0;
  }
#undef LUM
  // (black: every pixel of the column, but for what JPEG adds)
  int a = 0, b = 0;
  while (a < w / 2 && dark[a] < 34 * 8) a++;
  while (b < w / 2 && dark[w - 1 - b] < 34 * 8) b++;
  if (a >= w / 8 && b >= w / 8 && abs(a - b) <= w / 40 + 2) return (a > b ? a : b) + 1;
  // (blurred: the sharpest edge in each half, at the same place from its side, the sides smooth and the middle not)
  int l = 0, r = 0;
  for (int x = w / 8; x < w / 2 - w / 12; x++) { if (edge[x] > edge[l]) l = x; if (edge[w - x] > edge[r]) r = w - x; }
  if (!l || !r || abs(l - (w - r)) > w / 60 + 2) return 0;
  long side = 0, middle = 0, calm = 0;
  for (int x = 1; x < l - 1; x++) { side += rough[x] + rough[w - 1 - x]; calm += edge[x] + edge[w - x]; }
  for (int x = l + 2; x < r - 2; x++) middle += rough[x];
  side /= 2 * (l - 2); calm /= 2 * (l - 2); middle /= r - l - 4;
  return edge[l] > 5 * calm + 48 && edge[r] > 5 * calm + 48 && middle > 3 * side + 16 ? (l > w - r ? l : w - r) + 1 : 0;
}
static void own_shape(PicAsk *p, const uint8_t *b, size_t n) { // (before it's decoded)
  if (!p->shape || !pic_size(b, n, &p->iw, &p->ih) || p->iw <= 0 || p->ih <= 0) { p->iw = p->ih = 0; return; }
  p->w = p->most ? card_w(p->h, (float)p->iw / p->ih, p->least, p->most) : card_pic_w(p->h, clamp_aspect((float)p->iw / p->ih));
}
static void own_bars(PicAsk *p, LvPixels *px) { // (and after)
  const int cut = p->iw > p->ih ? side_bars(px) : 0, w = px->w - 2 * cut;
  if (cut <= 0 || w < px->h / 4) return;
  for (int y = 0; y < px->h; y++) memmove(px->rgba + (size_t)y * w * 4, px->rgba + ((size_t)y * px->w + cut) * 4, (size_t)w * 4);
  px->w = w; p->iw = w; p->ih = px->h;
}
// (a film's whole jacket, its front asked for: that's the right part of it, 47 in 100 of its width)
static int front_of(const uint8_t *b, size_t n, int w, int h, LvPixels *px) {
  int iw, ih;
  if (!pic_size(b, n, &iw, &ih) || iw <= ih) return decode_exact(b, n, w, h, px) == 0;
  int high = h, all = (int)((float)h * iw / ih + 0.5f), own = all * 473 / 1000;
  if (own < w) { high = h * w / own + 1; all = (int)((float)high * iw / ih + 0.5f); own = all * 473 / 1000; }
  if (own < w || decode_exact(b, n, all, high, px)) return 0;
  const int x = all - own + (own - w) / 2, y = (high - h) / 2;
  for (int k = 0; k < h; k++) memmove(px->rgba + (size_t)k * w * 4, px->rgba + ((size_t)(k + y) * all + x) * 4, (size_t)w * 4);
  px->w = w; px->h = h;
  return 1;
}
// (its bytes: made into a picture and handed over. The copy on the card after that, nobody waits for it. 0: a kept one that no
//  longer reads. It's gone from the card then, and is still to be fetched)
static int np_came(PicAsk *p, const uint8_t *b, size_t n, int fetched) {
  LvPixels px = {0};
  lv_trail(fetched ? "reads a picture that came from" : "reads a kept picture of", p->url);
  p->iw = p->ih = 0;
  if (b) own_shape(p, b, n);
  const int front = strstr(p->url, LV_JAV_FRONT) != NULL;
  if (b && p->fw && !front) { int w, h; if (pic_size(b, n, &w, &h) && w * 10 > h * 12) { p->flat = 1; if (p->fw > 0) { p->w = p->fw; p->h = p->fh; } } }
  if (b && p->uw) { int w, h; if (pic_size(b, n, &w, &h) && h * 10 > w * 11) { p->up = 1; p->w = p->uw; p->h = p->uh; } }
  int iw, ih;
  const int none = b && strstr(p->url, LV_WIDE_OF) && pic_size(b, n, &iw, &ih) && (iw < 480 || iw * 10 < ih * 13); // (the site's own sign, for a comic it has no picture of)
  const int ok = b && !none && (p->mark ? lv_mark(b, n, p->w, p->h, &px) == 0 : front ? front_of(b, n, p->w, p->h, &px) : decode_exact(b, n, p->w, p->h, &px) == 0);
  if (!ok) { px.rgba = NULL; p->iw = p->ih = 0; }
  else if (p->iw && p->shape == 1) own_bars(p, &px);
  if (!ok && !fetched && !is_own(p->url)) { char cp[200]; pv_path(p->url, cp, sizeof cp); sceIoRemove(cp); p->up = p->flat = 0; lv_trail(NULL, NULL); return 0; }
  char *url = p->url;
  p->url = NULL;
  np_over(p, &px);
  if (ok && fetched) pv_cache_put(url, b, n); // (only a picture that reads: an error page kept would never load again)
  else if (!ok && !fetched) { char cp[200]; pv_path(url, cp, sizeof cp); sceIoRemove(cp); }
  lv_trail(NULL, NULL);
  free(url);
  return 1;
}
// (it didn't come. The network's fault: asked for again in a second, in 3 and in 8; the site's: in 2, in 5 and in 12.
//  The time without Wi-Fi isn't counted. Only then is it said to have failed)
static void np_failed(PicAsk *p, int st) {
  if (!p->keep && (st < 0 || st == 429 || st >= 500) && p->tries < 3 && p->of->wanted(p)) {
    PicAsk again = *p;
    again.cancel = 0; again.page = 0;
    static const unsigned char IN[2][3] = {{2, 5, 12}, {1, 3, 8}};
    again.at = sceKernelGetProcessTimeWide() + IN[st < 0][p->tries] * 1000000ull;
    if (lv_net_online()) again.tries++;
    pthread_mutex_lock(&np_late_mx);
    const int room = np_nlate < NP_LATE;
    if (room) np_late[np_nlate++] = again;
    pthread_mutex_unlock(&np_late_mx);
    if (room) { memset(p, 0, sizeof *p); return; }
  }
  LvPixels none = {0};
  np_over(p, &none);
}
// (one of those whose time has come, or that nobody wants any more: 1 and it's out of the list. *in: in how
//  many seconds the next one's time comes, -1 when none is waiting)
static int np_again(PicAsk *p, int *in) {
  int got = 0;
  *in = -1;
  pthread_mutex_lock(&np_late_mx);
  const uint64_t t = np_nlate ? sceKernelGetProcessTimeWide() : 0;
  const int on = np_nlate && lv_net_online();
  for (int k = 0; k < np_nlate && !got; k++) {
    PicAsk *q = &np_late[k];
    if ((q->at > t || !on) && q->of->wanted(q)) { const int s = q->at > t ? (int)((q->at - t) / 1000000) + 1 : 2; if (*in < 0 || s < *in) *in = s; continue; }
    *p = *q;
    memmove(q, q + 1, (size_t)(--np_nlate - k) * sizeof *q);
    got = 1;
  }
  pthread_mutex_unlock(&np_late_mx);
  return got;
}
// (one that's only to be on the card: its bytes, as they came. Whether it's there already)
static void np_kept(PicAsk *p, const uint8_t *b, size_t n) { int w, h; LvPixels none = {0}; if (b && pic_size(b, n, &w, &h)) pv_cache_put(p->url, b, n); np_over(p, &none); }
static int np_there(const char *url) { char f[200]; SceIoStat st; pv_path(url, f, sizeof f); return sceIoGetstat(f, &st) >= 0 && st.st_size > 0; }
// The next to be fetched: what the pages want, the one on screen first, else one to be asked for again; and with
// nothing that's wanted now on its way (idle), one the page on screen may want later
static int np_next(PicAsk *p, int *in, int idle) {
  const int pages = flag_get(np_pages), front = np_front;
  for (int k = 0; k < pages; k++) {
    const NetPics *of = np_page[(front + k) % pages];
    memset(p, 0, sizeof *p);
    if (of->next(p)) { p->of = of; return 1; }
  }
  while (np_again(p, in)) {
    if (p->of->wanted(p)) return 1;
    LvPixels none = {0};
    np_over(p, &none);
  }
  const NetPics *const of = idle && !no_traces && pages ? np_page[front % pages] : NULL;
  while (of && of->far && of->far(p)) {
    p->of = of; p->keep = 1;
    if (p->url && !np_there(p->url)) return 1;
    free(p->url); memset(p, 0, sizeof *p);
  }
  return 0;
}
static int np_idle(const PicAsk *on) { int n = 0; for (int k = 0; k < NP_AT_ONCE; k++) if (on[k].of) n += on[k].keep ? 1 : NP_AT_ONCE; return n < NP_AT_ONCE - 1; } // (one way's left for what's wanted meanwhile)
static void *np_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  static const LvReq HEAD = {.method = "HEAD"};
  pin_to_core(1 + me); // (a core each, off the drawing thread's)
  LvMany *m = lv_many_new(NP_AT_ONCE);
  PicAsk on[NP_AT_ONCE];
  memset(on, 0, sizeof on);
  while (worker_run) {
    const unsigned seen = np_asked;
    int took = 0, in = -1;
    PicAsk p;
    while (lv_many_room(m) > 0 && np_next(&p, &in, np_idle(on))) {
      took = 1;
      if (!p.keep) np_busy();
      uint8_t *b = NULL;
      size_t n = 0;
      if (!p.url || !p.url[0]) { np_failed(&p, 404); continue; }
      if (is_own(p.url)) { if (own_get(p.url, &b, &n)) np_came(&p, b, n, 0); else np_failed(&p, 404); free(b); if (lv_many_running(m)) break; continue; }
      if (p.of->make) { LvPixels px = {0}; if (p.of->make(&p, &px)) { np_over(&p, &px); if (lv_many_running(m)) break; continue; } }
      const int sure = by_tmdb(p.url) || strstr(p.url, LV_LOGO_OF) != NULL; // (that there's none is kept too: a card's waited for that long otherwise, each time)
      if (sure && tmdb_known_none(p.url)) { np_failed(&p, 404); continue; }
      if (sure && pv_cache_get(p.url, &b, &n)) {
        const int none = tmdb_was_none(b, n), old = !none && n == 64; // (asked again a month on)
        if (none) { free(b); np_failed(&p, 404); continue; }
        const int read = !old && np_came(&p, b, n, 0);
        free(b);
        if (read) { if (lv_many_running(m)) break; continue; }
        b = NULL; n = 0;
      } else if (pv_cache_get(p.url, &b, &n)) { // (seen before: from the card)
        const int read = np_came(&p, b, n, 0);
        free(b); b = NULL; n = 0;
        if (read) { if (lv_many_running(m)) break; continue; }
      }
      int k = 0;
      while (k < NP_AT_ONCE - 1 && on[k].of) k++;
      on[k] = p;
      on[k].at = sceKernelGetProcessTimeWide();
      on[k].page = names_pic(on[k].url);
      // (it said nothing for 6 seconds the last time: some sites need 20 for a picture, and asked again and again for one they'd all but
      //  made they never got to send it. One of each three waits for such a one)
      on[k].slow = p.tries > 0;
      for (int i = 0; i < NP_AT_ONCE; i++) if (i != k && on[i].of && on[i].slow) on[k].slow = 0;
      if (by_tmdb(on[k].url)) {
        char path[600];
        on[k].page = TMDB_1;
        if (!lv_tmdb_search(on[k].url, 0, path, sizeof path) || !tmdb_ask(m, &on[k], path)) np_failed(&on[k], 404);
      } else { lv_trail("asks for a picture of", on[k].url); const size_t cap = p.cap ? p.cap : 4u << 20; if (!(on[k].slow ? lv_many_wait(m, on[k].url, p.of->rq, cap, &on[k].cancel, &on[k]) : lv_many_req(m, on[k].url, NULL, p.of->rq, NULL, cap, &on[k].cancel, &on[k]))) np_failed(&on[k], -1); }
    }
    if (!took && !lv_many_running(m)) { // (a list on its way: the connection its pictures will come over made meanwhile)
      char url[600];
      for (int k = 0, pages = flag_get(np_pages); k < pages && !took; k++) if (np_page[k]->warm && np_page[k]->warm(me, url, sizeof url) && lv_net_idle(url) <= me) took = lv_many_req(m, url, NULL, &HEAD, NULL, 4096, NULL, NULL);
    }
    if (lv_many_running(m)) {
      LvGot g;
      for (int k = 0; k < NP_AT_ONCE; k++) if (on[k].of && !on[k].keep) { np_busy(); break; }
      if (lv_many_next(m, took ? 0 : 40, &g)) {
        PicAsk *q = g.tag;
        char pic[600];
        if (q && q->keep) np_kept(q, g.st == 200 ? g.b : NULL, g.n);
        else if (q && q->page >= TMDB_1) {
          const int r = tmdb_next(m, q, &g, pic, sizeof pic);
          if (r == 0) { tmdb_none(q->url); np_failed(q, 404); }
          else if (r == 2) { q->page = 2; q->at = sceKernelGetProcessTimeWide(); if (!lv_many_req(m, pic, NULL, NULL, NULL, 4u << 20, &q->cancel, q)) np_failed(q, -1); }
          else if (r != 1) np_failed(q, r);
        } else if (q && q->page == 1 && g.st == 200 && g.b && g.n && (strstr(q->url, LV_LOGO_OF) ? lv_logo_of((const char *)g.b, q->url, pic, sizeof pic) : lv_wide_of((const char *)g.b, pic, sizeof pic))) { // (the picture itself, then)
          q->page = 2; q->at = sceKernelGetProcessTimeWide();
          if (!lv_many_req(m, pic, NULL, q->of->rq, NULL, q->cap ? q->cap : 4u << 20, &q->cancel, q)) np_failed(q, -1);
        } else if (q && q->page == 1) { if (g.st == 200 && strstr(q->url, LV_LOGO_OF)) tmdb_none(q->url); np_failed(q, g.st == 200 ? 404 : g.st); }
        else if (q && g.st == 200 && g.b && g.n) { const uint64_t since = q->at; np_came(q, g.b, g.n, 1); load_took(LD_PREVIEW, since); }
        else if (q) np_failed(q, g.st == 200 ? 404 : g.big ? 413 : g.st);
        free(g.b);
      }
      // (another search, another page: what's still on its way for the last one is let go of, unless it's all but here)
      const uint64_t t = sceKernelGetProcessTimeWide();
      // (and one that nothing has come of for 6 seconds is asked for again, on another connection, instead of holding up those behind it; then it's given 40)
      for (int k = 0; k < NP_AT_ONCE; k++) if (on[k].of && !on[k].cancel && t - on[k].at > 700000 && ((!on[k].keep && !on[k].of->wanted(&on[k])) || (t - on[k].at > (on[k].slow ? 40000000u : 6000000u) && on[k].page < TMDB_1 && !lv_many_had(m, &on[k])))) on[k].cancel = 1;
      continue;
    }
    if (took) continue;
    pthread_mutex_lock(&np_mx);
    if (seen == np_asked && worker_run) {
      struct timespec until;
      if (in >= 0) { clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += in; pthread_cond_timedwait(&np_cv, &np_mx, &until); }
      else pthread_cond_wait(&np_cv, &np_mx);
    }
    pthread_mutex_unlock(&np_mx);
  }
  lv_many_free(m);
  return NULL;
}
// (a page's first look: its pictures are fetched from now on)
static void np_start(const NetPics *page) {
  pthread_mutex_lock(&np_mx);
  int there = 0;
  for (int k = 0; k < np_pages; k++) there |= np_page[k] == page;
  if (!there && np_pages < NP_PAGES) { np_page[np_pages] = page; flag_set(np_pages, np_pages + 1); }
  static Threads th = {.what = np_main, .kb = 512, .many = NP_THREADS}; // (they decode pictures)
  threads_begin(&th); // (one that won't start, the memory being short for a moment: tried again next time)
  pthread_mutex_unlock(&np_mx);
}
