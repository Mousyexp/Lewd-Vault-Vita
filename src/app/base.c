// The base: the debug log, memory and textures, worker threads, the screen's layout constants.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#include <psp2/kernel/clib.h>
#ifdef LV_DEBUG
// (the last mark passed, for the freeze detector to say where the drawing thread stopped)
static const char *volatile pt_where = "start";
// (debug builds: PT("label") logs the time since the last mark when it's over 4 ms)
static uint64_t pt_last;
#define PT0() (pt_last = sceKernelGetProcessTimeWide())
// (and each slow one tallied by its label and the screen: the Test kit's reports list the worst)
static struct { const char *label; int screen; unsigned n; uint32_t max_us; uint64_t sum_us; } pt_tab[64];
static void pt_note(const char *label, int scr, uint32_t us) {
  for (int k = 0; k < 64; k++) {
    if (!pt_tab[k].label) { pt_tab[k].label = label; pt_tab[k].screen = scr; }
    else if (pt_tab[k].label != label || pt_tab[k].screen != scr) continue;
    pt_tab[k].n++; pt_tab[k].sum_us += us; if (us > pt_tab[k].max_us) pt_tab[k].max_us = us;
    return;
  }
}
#define PT(label) do { uint64_t n_ = sceKernelGetProcessTimeWide(); pt_where = (label); if (pt_last && n_ - pt_last > 4000) { pt_note(label, (int)screen, (uint32_t)(n_ - pt_last)); LOG("pt %s %.1fms\n", label, (n_ - pt_last) / 1000.0); n_ = sceKernelGetProcessTimeWide(); } pt_last = n_; } while (0)
#else
#define PT(label) do { } while (0)
#define PT0() do { } while (0)
#endif
#ifdef LV_DEBUG
// (debug builds' log: the lines queued and written by a thread of their own. Written in place, a line
//  from the drawing thread waited for the memory card, up to 11 s while it was busy: the app froze)
static pthread_mutex_t logq_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t logq_cv = PTHREAD_COND_INITIALIZER;
static char logq[32768];
static int logq_n, logq_on;
static void *logq_main(void *a) {
  (void)a;
  static char out[sizeof logq];
  for (;;) {
    pthread_mutex_lock(&logq_mx);
    while (!logq_n) pthread_cond_wait(&logq_cv, &logq_mx);
    int n = logq_n; memcpy(out, logq, n); logq_n = 0;
    pthread_mutex_unlock(&logq_mx);
    SceUID f = sceIoOpen("ux0:data/LWDV00001/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (f >= 0) { sceIoWrite(f, out, n); sceIoClose(f); }
  }
  return NULL;
}
void lv_log_line(const char *b, int n); // (net.c, video.c, drive.c: the same queue)
static void logq_add(const char *b, int n) {
  if (n <= 0) return;
  if (n > 255) n = 255;
  pthread_mutex_lock(&logq_mx);
  if (!logq_on) { pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64 * 1024); logq_on = pthread_create(&t, &at, logq_main, NULL) == 0 ? 1 : -1; }
  if (logq_on != 1) { // (no thread: as before)
    pthread_mutex_unlock(&logq_mx);
    SceUID f = sceIoOpen("ux0:data/LWDV00001/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (f >= 0) { sceIoWrite(f, b, n); sceIoClose(f); }
    return;
  }
  if (logq_n + n <= (int)sizeof logq) { memcpy(logq + logq_n, b, n); logq_n += n; } // (full: the line dropped, never a wait)
  pthread_cond_signal(&logq_cv);
  pthread_mutex_unlock(&logq_mx);
}
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); logq_add(lb_, ln_); } while (0)
void lv_log_line(const char *b, int n) { logq_add(b, n); }
#else
#define LOG(...) do { } while (0)
#endif

// An app file's text (favourites, settings, where each comic was left...), made in memory on the
// drawing thread and handed to the writer thread (file_save): written in place, a heart tapped or a
// page turned waited for the memory card, a moment, or seconds while the card was busy with a download.
typedef struct { char *s; size_t n, cap; int bad; } MemF;
static void mf_printf(MemF *m, const char *fmt, ...) {
  if (m->bad) return;
  for (int tries = 0; tries < 3; tries++) {
    size_t room = m->cap - m->n;
    va_list a;
    va_start(a, fmt);
    int w = m->s ? vsnprintf(m->s + m->n, room, fmt, a) : -2;
    va_end(a);
    if (w >= 0 && (size_t)w < room) { m->n += w; return; }
    if (w == -1) break;
    size_t need = m->n + (w > 0 ? (size_t)w : 0) + 1, cap = m->cap ? m->cap : 1024;
    while (cap < need) cap *= 2;
    char *s = realloc(m->s, cap);
    if (!s) break;
    m->s = s; m->cap = cap;
  }
  m->bad = 1;
}
static void file_save(const char *path, MemF *m); // (after the writer thread: takes m's text)
// A worker thread onto one of the user cores (0: the drawing thread's; 1 and 2 for the work), as
// the Vita wants it: the drawing thread is never pre-empted by decoding or the network.
// The drawing thread has core 0 to itself; every worker may run on core 1 or 2, the system putting it
// on the freer one (pinned to one core each, most of them landed on core 2 while core 1 idled).
static void pin_to_core(int core) {
  int mask = core <= 0 ? SCE_KERNEL_CPU_MASK_USER_0 : (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), mask);
}
// A thread's wait for a condition is one wait. VitaSDK's pthread library makes it out of slices of half
// a millisecond, to see between two of them whether the thread was cancelled: every thread with nothing
// to do woke 2,000 times a second, about ten of them all the while a video plays. Nothing here cancels a
// thread (nor do the libraries), so this takes its place, with the library's own wait for a thread that
// can't be cancelled. (The app's own code is linked first, and the first one counts: CMakeLists.txt.)
int pte_osSemaphorePend(int sem, unsigned *ms);
int pte_osSemaphoreCancellablePend(int sem, unsigned *ms) {
  unsigned least = 1; // (0: its time is up already)
  return pte_osSemaphorePend(sem, ms && !*ms ? &least : ms);
}
// The C heap: 128 MB. Measured in use: a few MB browsing, ~30 MB at most while a big picture is
// decoded (a vault of 10,000 items adds a few MB of strings). What it doesn't take is left to the
// textures that don't fit in video memory (tex_new), the video player and the system: a Vita app has
// about 256 MB in all, and a heap that asked for most of it left them short.
int _newlib_heap_size_user = 128 * 1024 * 1024;
const SceSize sceUserMainThreadStackSize = 1024 * 1024;
// A texture: in video memory (vita2d's default) and, when that's full, in main memory instead of
// failing (the GPU reads either; video memory is only 128 MB, shared with the screen's buffers).
// Never right up to the limit: a little over it is a crash, so each memory keeps a reserve free (about
// 6% of video memory's 128 MB, and of an app's ~256 MB of main memory). A texture that would eat into
// a reserve goes to the other memory, or isn't made at all (its card shows a ring, or "can't be shown").
#define RESERVE_CDRAM (8u << 20)
#define RESERVE_USER (16u << 20)
static int mem_free(int *user, int *cdram) {
  SceKernelFreeMemorySizeInfo i;
  memset(&i, 0, sizeof i);
  i.size = sizeof i;
  if (sceKernelGetFreeMemorySize(&i) < 0) return -1;
  *user = i.size_user; *cdram = i.size_cdram;
  return 0;
}
// (main memory comes in 4 KiB pages; a texture this small goes there, not into a 256 KiB granule)
#define SMALL_TEX (128u << 10)
static vita2d_texture *in_main_memory(vita2d_texture *(*make)(unsigned, unsigned, const char *), unsigned w, unsigned h, const char *path) {
  SceKernelMemBlockType was = vita2d_texture_get_alloc_memblock_type();
  vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE);
  vita2d_texture *t = make(w, h, path);
  vita2d_texture_set_alloc_memblock_type(was);
  return t;
}
static vita2d_texture *make_empty(unsigned w, unsigned h, const char *path) { (void)path; return vita2d_create_empty_texture(w, h); }
static vita2d_texture *make_png(unsigned w, unsigned h, const char *path) { (void)w; (void)h; return vita2d_load_PNG_file(path); }
// An icon's PNG (a few KB of pixels): in main memory, not a 256 KiB granule of video memory each
static vita2d_texture *load_png_small(const char *path) { return in_main_memory(make_png, 0, 0, path); }
static void make_room(size_t need); // (the parts not on screen let go, if memory is short: below)
static int (*tex_no_room)(void); // (app/memory.c's release_hidden_now, once there is one; main thread only)
vita2d_texture *tex_new(unsigned w, unsigned h) {
  // (video memory comes in 256 KiB granules: a small texture still takes a whole one)
  long need = ((long)((w + 7) & ~7u) * h * 4 + 4096 + 0x3FFFF) & ~0x3FFFFL;
  int user = 0, cdram = 0, known = mem_free(&user, &cdram) == 0;
  vita2d_texture *t = NULL;
  if ((size_t)((w + 7) & ~7u) * h * 4 <= SMALL_TEX && (!known || user > (int)RESERVE_USER + (1 << 20)) && (t = in_main_memory(make_empty, w, h, NULL))) return t;
  if (!known || cdram - need >= (long)RESERVE_CDRAM) t = vita2d_create_empty_texture(w, h);
  if (t) return t;
  if (known && user - need < (long)RESERVE_USER) {
    // (no room: the parts not on screen give theirs back at once, and it's tried once more)
    static int again;
    if (!again && tex_no_room && tex_no_room()) { again = 1; t = tex_new(w, h); again = 0; return t; }
    LOG("tex_new %ux%u: no room (user %d, cdram %d)\n", w, h, user, cdram);
    return NULL;
  }
  SceKernelMemBlockType was = vita2d_texture_get_alloc_memblock_type();
  vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE);
  t = vita2d_create_empty_texture(w, h);
  vita2d_texture_set_alloc_memblock_type(was);
  return t;
}
// The C heap the same way: room for `need` more bytes and still under 95% of it.
// A worker's wait for work (its mutex held, as pthread_cond_wait). With a connection open and nothing
// to do for 20 s, the connection is closed: a part of the app left behind keeps no sockets.
static void wait_work(pthread_cond_t *cv, pthread_mutex_t *mx, LvHttp *h) {
  if (!lv_http_has_conn(h)) { pthread_cond_wait(cv, mx); return; }
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_sec += 20;
  if (pthread_cond_timedwait(cv, mx, &until) == 0) return;
  pthread_mutex_unlock(mx); // (closing may say goodbye to the server: not with the lock held)
  lv_http_drop(h);
  pthread_mutex_lock(mx);
}
static int heap_room(size_t need) {
  struct mallinfo mi = mallinfo();
  size_t heap = (size_t)_newlib_heap_size_user, used = (size_t)mi.uordblks;
  return used + need <= heap / 100 * 95;
}

#define W 960
#define H 544
#define POOL_SIZE (4 * 1024 * 1024) // (vita2d's per-frame vertex pool: three frames' thirds, main())
#define DATA "ux0:data/LWDV00001"
// The header (one row of large buttons) and the floating tab bar tuck away while the Library or the
// Browser is scrolled down, and come back on the way up: chrome_hide goes 0 (shown) to 1 (tucked).
static float chrome_hide, chrome_target;
#define TOP_FULL (screen == S_WEB || screen == S_MANGA || screen == S_LIBRARY ? 64 : 56) // (the Browser's and the Library's rows 15% taller: room for bigger icons)
#define HDR_PAD ((TOP_FULL - 56) / 2) // (the 40 px buttons kept in the middle of a taller row)
#define TOP ((int)(TOP_FULL * (1 - chrome_hide) + 0.5f)) // (where the content starts)
#define HDR_Y (TOP - TOP_FULL)                            // (the header's own top: 0, or above the screen)
#define BAR ((int)(80 - 36 * chrome_hide))                // (the tab bar's room)
#define COLS 6
#define CARD_W 148
#define CARD_H 197
#define GAP 8
#define MARGIN ((W - COLS * CARD_W - (COLS - 1) * GAP) / 2)
// (a thumbnail is kept whole, up to 336 x 168: a 2:1 landscape picture at a row's full height, or
// a portrait one 168 tall)
#define CELL_W 336
#define CELL_H 168
#define SLOTS 72 // (four atlases of 18 cells; the Browser has four more)
