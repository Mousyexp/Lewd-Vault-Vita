// The large textures that come and go with the pages: a sheet of pictures (4 MB), a banner (1.5 MB).
// (part of main.c's one translation unit: #included there, in order; see main.c. tests/bigs_test.c)
// Taking that much from the system and telling the GPU of it, or giving it back, is a screen missed, and a page that opens
// after another gave back three sheets and took two. So a few are kept: one that's let go of is the next page's, a helper
// makes what's missing of them, and gives back what's too many. Only while there's plenty of video memory and no video is
// open; when it's short they're the first to go.
enum { BIG_SHEET, BIG_BANNER, BIGS, BIG_MOST = 2 };
static const struct { unsigned w, h; int most; } BIG_OF[BIGS] = {{1024, 1024, 2}, {960, 400, 2}};
#define BIG_PLENTY (24u << 20) // (so much video memory is left over with one more of them)
static struct { pthread_mutex_t mx; vita2d_texture *t[BIGS][BIG_MOST]; volatile int busy; unsigned again; } bigs = {.mx = PTHREAD_MUTEX_INITIALIZER};
static int big_kind(unsigned w, unsigned h) { for (int k = 0; k < BIGS; k++) if (BIG_OF[k].w == w && BIG_OF[k].h == h) return k; return -1; }
static int big_put(int k, vita2d_texture *t) { // (bigs.mx held. 0: there are as many as are kept)
  for (int i = 0; i < BIG_OF[k].most; i++) if (!bigs.t[k][i]) { bigs.t[k][i] = t; return 1; }
  return 0;
}
static vita2d_texture *big_take(unsigned w, unsigned h) { // (one that's ready, whatever was in it. NULL: none like it)
  const int k = big_kind(w, h);
  vita2d_texture *t = NULL;
  if (k < 0 || plain_way || !lock_now(&bigs.mx)) return NULL;
  for (int i = 0; i < BIG_MOST && !t; i++) { t = bigs.t[k][i]; bigs.t[k][i] = NULL; }
  pthread_mutex_unlock(&bigs.mx);
  if (t) tex_over(t, vita2d_texture_get_datap(t), w, h); // (as a new one is)
  return t;
}
static int big_there(unsigned w, unsigned h) { // (whether one is: racy, good enough to go by)
  const int k = big_kind(w, h);
  for (int i = 0; k >= 0 && i < BIG_MOST; i++) if (__atomic_load_n(&bigs.t[k][i], __ATOMIC_ACQUIRE)) return 1;
  return 0;
}
static int big_room(int k) { // (memory for one more of those)
  int user = 0, cdram = 0;
  return mem_free(&user, &cdram) == 0 && cdram >= (int)(BIG_OF[k].w * BIG_OF[k].h * 4 + RESERVE_CDRAM + BIG_PLENTY);
}
static int big_comes(int k) { return !plain_way && !big_there(BIG_OF[k].w, BIG_OF[k].h) && !lean() && !lv_video_any() && (int)(frame_no - bigs.again) >= -1 && big_room(k); } // (none now, but in a frame or two)
static int big_keep(vita2d_texture *t) { // (one the GPU's done with. 1: it's kept for the next page)
  const int k = big_kind(vita2d_texture_get_width(t), vita2d_texture_get_height(t));
  int user = 0, cdram = 0;
  if (k < 0 || plain_way || lean() || lv_video_any() || mem_free(&user, &cdram) != 0 || cdram < (int)(RESERVE_CDRAM + BIG_PLENTY) || !lock_now(&bigs.mx)) return 0;
  const int kept = big_put(k, t);
  pthread_mutex_unlock(&bigs.mx);
  return kept;
}
static void *bigs_main(void *arg) { // (a helper: those that are missing)
  (void)arg;
  for (int k = 0; k < BIGS; k++) for (int i = 0; i < BIG_OF[k].most; i++) {
    pthread_mutex_lock(&bigs.mx);
    int n = 0;
    for (int j = 0; j < BIG_OF[k].most; j++) n += bigs.t[k][j] != NULL;
    pthread_mutex_unlock(&bigs.mx);
    if (n >= BIG_OF[k].most || !big_room(k) || lv_video_any()) break;
    vita2d_texture *t = tex_in(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BIG_OF[k].w, BIG_OF[k].h, 0);
    if (!t) break;
    pthread_mutex_lock(&bigs.mx);
    const int kept = big_put(k, t);
    pthread_mutex_unlock(&bigs.mx);
    if (!kept) vita2d_free_texture(t); // (one was let go of meanwhile)
  }
  __atomic_store_n(&bigs.busy, 0, __ATOMIC_RELEASE);
  return NULL;
}
static void bigs_look(void) { // (every frame: whether some are missing, and there's the memory for them)
  if (__atomic_load_n(&bigs.busy, __ATOMIC_ACQUIRE) || (int)(frame_no - bigs.again) < 0 || plain_way || lean() || lv_video_any()) return;
  int want = 0;
  for (int k = 0; k < BIGS && !want; k++) for (int i = 0; i < BIG_OF[k].most; i++) if (!__atomic_load_n(&bigs.t[k][i], __ATOMIC_ACQUIRE)) { want = 1 + k; break; }
  if (!want) return;
  bigs.again = frame_no + 1;
  if (!big_room(want - 1)) { bigs.again = frame_no + 20; return; } // (looked at again in a moment)
  __atomic_store_n(&bigs.busy, 1, __ATOMIC_RELEASE);
  if (!aside_idle(bigs_main, NULL)) __atomic_store_n(&bigs.busy, 0, __ATOMIC_RELEASE);
}
static int bigs_shed(void) { // (memory's short: all of them given back, now. How many)
  int n = 0;
  pthread_mutex_lock(&bigs.mx);
  for (int k = 0; k < BIGS; k++) for (int i = 0; i < BIG_MOST; i++) if (bigs.t[k][i]) { vita2d_free_texture(bigs.t[k][i]); bigs.t[k][i] = NULL; n++; }
  pthread_mutex_unlock(&bigs.mx);
  bigs.again = frame_no + 300;
  return n;
}
// Those that are given back, by a helper (the GPU's done with them)
typedef struct { int n; vita2d_texture *t[24]; } Gone;
static void *gone_main(void *arg) {
  Gone *g = arg;
  for (int k = 0; k < g->n; k++) tex_gone(g->t[k]);
  free(g);
  return NULL;
}
