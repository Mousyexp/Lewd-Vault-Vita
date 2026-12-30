// The base: the debug log, memory and textures, worker threads, the screen's layout constants.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#include <psp2/kernel/clib.h>
#include "../media/pieces.h"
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
#define PT(label) do { lv_trail_step = (label); } while (0)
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
static void kept_put(const char *path, const char *text); // (kept.c: the little files, in memory)
// App files that are there but couldn't be read (no memory, a card that doesn't answer just then). What the app has of
// them instead, nothing, isn't written over them: job_write (writer.c).
static char unread_names[24][48];
static pthread_mutex_t urmx = PTHREAD_MUTEX_INITIALIZER;
static int unread(const char *path, int set) { // (1: it's one of them. set: 1 it is from now on, -1 no more, 0 only asked)
  const char *s = strrchr(path, '/');
  s = s ? s + 1 : path;
  int at = -1, room = -1;
  pthread_mutex_lock(&urmx);
  for (int k = 0; k < 24; k++) if (!strcmp(unread_names[k], s)) at = k; else if (room < 0 && !unread_names[k][0]) room = k;
  if (at >= 0 && set < 0) unread_names[at][0] = 0;
  if (at < 0 && set > 0 && room >= 0) snprintf(unread_names[room], sizeof unread_names[0], "%s", s);
  pthread_mutex_unlock(&urmx);
  return at >= 0;
}
#define COUNT(a) ((int)(sizeof a / sizeof *a))
static FILE *app_open(const char *path, const char *how) { // (one of them to read, or NULL)
  for (int go = 0; go < 4; go++) {
    if (go) sceKernelDelayThread(50 * 1000); // (it's there: once more, in a moment)
    errno = 0;
    FILE *f = fopen(path, how);
    if (f) { unread(path, -1); return f; }
    if (errno == ENOENT) return NULL;
  }
  unread(path, 1);
  return NULL;
}
static int on_card(const char *path) { SceIoStat st; return path[0] && sceIoGetstat(path, &st) >= 0; } // (never on the drawing thread: 1 to 10 ms)
// (a file of the app's own, whole: malloc'd, or NULL)
static char *file_text(const char *path) {
  FILE *f = app_open(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  rewind(f);
  char *b = n >= 0 && n < 8 * 1024 * 1024 ? malloc((size_t)n + 1) : NULL;
  if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
  if (b) b[n] = 0; else unread(path, 1);
  fclose(f);
  return b;
}
// A worker thread onto one of the user cores (0: the drawing thread's; 1 and 2 for the work), as
// the Vita wants it: the drawing thread is never pre-empted by decoding or the network.
// The drawing thread has core 0 to itself; every worker may run on core 1 or 2, the system putting it
// on the freer one (pinned to one core each, most of them landed on core 2 while core 1 idled).
static void pin_to_core(int core) {
  int mask = core <= 0 ? SCE_KERNEL_CPU_MASK_USER_0 : (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), mask);
}
// The drawing thread's way in to what others hold for a moment, frame after frame: one of them may be off the
// processor just then (the decoders go first), and the screen would wait along. Not now: the next frame, then.
#ifdef LV_STRICT
int lv_strict_refuse(void); // (core/strict.c: now and then, as if another thread had it)
static int lock_now(pthread_mutex_t *m) { return !lv_strict_refuse() && pthread_mutex_trylock(m) == 0; }
#else
static int lock_now(pthread_mutex_t *m) { return pthread_mutex_trylock(m) == 0; }
#endif
#ifdef LV_DEBUG
// (and within one of them, what of it took 2 ms or more: PN0(), then PN("what") after each piece. The drawing thread's alone)
// (and what each comes to, over the frames of a `perf` line: how long in a frame, on the average and at most)
static struct { const char *label; uint32_t sum, max; } pn_tab[48];
static void pn_note(const char *label, int scr, uint64_t from) {
  const uint64_t us = sceKernelGetProcessTimeWide() - from;
  for (int k = 0; k < 48; k++) {
    if (!pn_tab[k].label) pn_tab[k].label = label; else if (pn_tab[k].label != label) continue;
    pn_tab[k].sum += (uint32_t)us; if (us > pn_tab[k].max) pn_tab[k].max = (uint32_t)us;
    break;
  }
  if (us < 2000) return;
  pt_note(label, scr, (uint32_t)us); LOG("pn   %s %.1fms\n", label, us / 1000.0);
}
static int marks_on = 1; // (every other half second nothing's marked nor counted: what a frame takes without all that, `plain`)
#define PN0() uint64_t pn_at = marks_on ? sceKernelGetProcessTimeWide() : 0
#define PN(label) do { lv_trail_step = (label); if (marks_on) { pn_note(label, (int)screen, pn_at); pn_at = sceKernelGetProcessTimeWide(); } } while (0)
#else
#define PN(label) do { lv_trail_step = (label); } while (0)
#define PN0() do { } while (0)
#endif
#ifdef LV_DEBUG
static void pn_tell(unsigned frames) { // (its longest first, on a line of its own)
  char l[700]; int n = 0;
  for (int go = 0; go < 14 && frames; go++) {
    int b = -1;
    for (int k = 0; k < 48 && pn_tab[k].label; k++) if (pn_tab[k].sum && (b < 0 || pn_tab[k].sum > pn_tab[b].sum)) b = k;
    if (b < 0 || n > 600) break;
    n += snprintf(l + n, sizeof l - (size_t)n, "%s%s %.0f/%.0f", n ? ", " : "", pn_tab[b].label, (double)pn_tab[b].sum / frames, (double)pn_tab[b].max);
    pn_tab[b].sum = 0;
  }
  if (n) LOG("parts (us a frame, average/most): %s\n", l);
  memset(pn_tab, 0, sizeof pn_tab);
}
#endif
// Work on the memory card that nobody's waiting for (core/card.h): a rest before each piece of it, and none
// of it as long as a video's open
static void card_rest(int ms) {
  if (ms) sceKernelDelayThread((unsigned)ms * 1000);
  while (lv_video_any()) sceKernelDelayThread(500 * 1000);
}
// (a big file being copied into the vault, or read for a sync, n bytes of it just now (lv_file_rest): 4 MB a
//  second at most while a video plays, so that the card is never kept from it for long)
static void file_rest(size_t n) { if (lv_video_any()) sceKernelDelayThread((unsigned)(n / 4)); }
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
// (as vita2d makes one, and vita2d_free_texture lets go of it as of any other, but for the clearing: that's the
//  processor's, 2 to 3 ms for a picture as big as the screen and more than 6 for a comic's page as wide as it, of
//  a frame's 16. Only where something's drawn before every pixel is written, `clear`)
// (what's past a picture's edge is its edge again, not its other side: drawn between pixels, or bigger than it is, its
//  outermost row was mixed with the one from over there, a line that flickered as it moved)
static void tex_ends(vita2d_texture *t) { sceGxmTextureSetUAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP); sceGxmTextureSetVAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP); }
static void tex_over(vita2d_texture *t, void *p, unsigned w, unsigned h) { sceGxmTextureInitLinear(&t->gxm_tex, p, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, 0); tex_ends(t); } // (one that lies there, w by h)
static vita2d_texture *tex_in(SceKernelMemBlockType type, unsigned w, unsigned h, int clear) {
  if (!w || !h || w > 4096 || h > 4096) return NULL;
  const unsigned grain = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256u << 10 : 4096, stride = (w + 7) & ~7u;
  const SceSize n = (stride * h * 4 + grain - 1) / grain * grain;
  vita2d_texture *t = calloc(1, sizeof *t);
  void *p = NULL;
  if (!t) return NULL;
  t->data_UID = sceKernelAllocMemBlock("lv_picture", type, n, NULL);
  if (t->data_UID < 0) { free(t); return NULL; }
  if (sceKernelGetMemBlockBase(t->data_UID, &p) < 0 || !p || sceGxmMapMemory(p, n, SCE_GXM_MEMORY_ATTRIB_RW) < 0) { sceKernelFreeMemBlock(t->data_UID); free(t); return NULL; }
  if (clear) memset(p, 0, n);
  tex_over(t, p, w, h);
  return t;
}
// The small ones' memory: taking some from the system and telling the GPU of it (and giving it back) takes milliseconds, and
// a logo, a site's icon or a strip of a video's pictures was a frame missed each time. So a piece of main memory and one of
// video memory are taken once, before the first frame, and they're cut from those (media/pieces.h)
enum { LOT_MAIN, LOT_VIDEO, LOTS };
#define LOT_TEX (512u << 10) // (the largest that's cut from the video memory's)
static const struct { SceKernelMemBlockType type; unsigned size; } LOT[LOTS] = {{SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 7u << 20}, {SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 6u << 20}}; // (every site's icon and twenty-six names on cards; fourteen names on a banner, and what else is that large)
static int plain_way; // (1: nothing's cut from those nor kept for the next page, each picture has memory of its own from the system: screens/comics.c, cm_net)
static struct { Pieces p; uint8_t *mem; SceUID uid; unsigned no; } lots[LOTS]; // (no: when there was no room for it)
static pthread_mutex_t lot_mx = PTHREAD_MUTEX_INITIALIZER;
static unsigned lot_now(void) { return (unsigned)(sceKernelGetProcessTimeWide() >> 20) + 1; } // (about a second)
static int lot_make(int k) {
  int user = 0, cdram = 0;
  void *p = NULL;
  if (lots[k].mem) return 1;
  if (lots[k].no && lot_now() - lots[k].no < 30) return 0;
  lots[k].no = lot_now();
  if (mem_free(&user, &cdram) || (k == LOT_VIDEO ? cdram < (int)(RESERVE_CDRAM + (16u << 20)) : user < (int)(RESERVE_USER + (16u << 20)))) return 0;
  const SceUID uid = sceKernelAllocMemBlock("lv_small", LOT[k].type, LOT[k].size, NULL);
  if (uid < 0) return 0;
  if (sceKernelGetMemBlockBase(uid, &p) < 0 || !p || sceGxmMapMemory(p, LOT[k].size, SCE_GXM_MEMORY_ATTRIB_RW) < 0) { sceKernelFreeMemBlock(uid); return 0; }
  lots[k].uid = uid; lots[k].mem = p; lots[k].no = 0;
  pieces_start(&lots[k].p, LOT[k].size);
  return 1;
}
static vita2d_texture *lot_tex(unsigned w, unsigned h, int clear) { // (NULL: it's not a small one, or there's no room)
  const size_t n = (size_t)((w + 7) & ~7u) * h * 4;
  const int k = n <= SMALL_TEX ? LOT_MAIN : LOT_VIDEO;
  if (!n || n > LOT_TEX || plain_way || !lock_now(&lot_mx)) return NULL;
  const int at = lot_make(k) ? pieces_take(&lots[k].p, n) : -1;
  pthread_mutex_unlock(&lot_mx);
  if (at < 0) return NULL;
  vita2d_texture *t = calloc(1, sizeof *t);
  uint8_t *p = lots[k].mem + (size_t)at * PIECE_PAGE;
  if (!t) { pthread_mutex_lock(&lot_mx); pieces_let(&lots[k].p, at); pthread_mutex_unlock(&lot_mx); return NULL; }
  if (clear) memset(p, 0, n);
  t->data_UID = -1;
  tex_over(t, p, w, h);
  return t;
}
static int in_lot(const vita2d_texture *t) { const uint8_t *p = vita2d_texture_get_datap(t); for (int k = 0; k < LOTS; k++) if (lots[k].mem && p >= lots[k].mem && p < lots[k].mem + LOT[k].size) return 1; return 0; }
// A texture let go of for good, whichever memory it's in (the GPU's done with it)
static void tex_gone(vita2d_texture *t) {
  if (!t) return;
  const uint8_t *p = vita2d_texture_get_datap(t);
  for (int k = 0; k < LOTS; k++) if (lots[k].mem && p >= lots[k].mem && p < lots[k].mem + LOT[k].size) {
    pthread_mutex_lock(&lot_mx); pieces_let(&lots[k].p, (int)((size_t)(p - lots[k].mem) / PIECE_PAGE)); pthread_mutex_unlock(&lot_mx);
    free(t);
    return;
  }
  vita2d_free_texture(t);
}
static int bigs_shed(void); static vita2d_texture *big_take(unsigned w, unsigned h); // (app/bigs.c)
static int lots_shed(void) { // (memory's short: those nobody has anything in are given back. How many)
  int n = 0;
  pthread_mutex_lock(&lot_mx);
  for (int k = 0; k < LOTS; k++) if (lots[k].mem && !lots[k].p.held) { sceGxmUnmapMemory(lots[k].mem); sceKernelFreeMemBlock(lots[k].uid); lots[k].mem = NULL; lots[k].no = lot_now(); n++; }
  pthread_mutex_unlock(&lot_mx);
  return n + bigs_shed();
}
// (n of `side` by `side` in the GPU's own compressed blocks, one after another in one piece of memory, for media/blocks.h
//  to fill: that piece, to be let go of as any other texture is, and each of them in `one`)
static vita2d_texture *tex_blocks(SceKernelMemBlockType type, unsigned side, int many, vita2d_texture *one) {
  vita2d_texture *t = calloc(1, sizeof *t);
  const SceSize n = side * side / 2 * (unsigned)many;
  void *p = NULL;
  if (!t) return NULL;
  t->data_UID = sceKernelAllocMemBlock("lv_blocks", type, n, NULL);
  if (t->data_UID < 0) { free(t); return NULL; }
  if (sceKernelGetMemBlockBase(t->data_UID, &p) < 0 || !p || sceGxmMapMemory(p, n, SCE_GXM_MEMORY_ATTRIB_RW) < 0) { sceKernelFreeMemBlock(t->data_UID); free(t); return NULL; }
  memset(one, 0, (unsigned)many * sizeof *one);
  for (int k = 0; k < many; k++) {
    sceGxmTextureInitSwizzled(&one[k].gxm_tex, (uint8_t *)p + side * side / 2 * (unsigned)k, SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, side, side, 0);
    tex_ends(&one[k]);
    vita2d_texture_set_filters(&one[k], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
  t->gxm_tex = one[0].gxm_tex;
  return t;
}
static void make_room(size_t need); // (the parts not on screen let go, if memory is short: below)
static int (*tex_no_room)(void); // (app/memory.c's release_hidden_now, once there is one; main thread only)
static vita2d_texture *tex_take(unsigned w, unsigned h, int clear);
static vita2d_texture *tex_get(unsigned w, unsigned h, int clear) {
#ifdef LV_DEBUG
  const uint64_t from = sceKernelGetProcessTimeWide();
  vita2d_texture *t = tex_take(w, h, clear);
  if (sceKernelGetProcessTimeWide() - from > 2000) LOG("pn   picture memory %ux%u %.1fms\n", w, h, (sceKernelGetProcessTimeWide() - from) / 1000.0);
  return t;
#else
  return tex_take(w, h, clear);
#endif
}
static vita2d_texture *tex_take(unsigned w, unsigned h, int clear) {
  // (video memory comes in 256 KiB granules: a small texture still takes a whole one)
  vita2d_texture *t = lot_tex(w, h, clear);
  if (t || (!clear && (t = big_take(w, h)))) return t;
  long need = ((long)((w + 7) & ~7u) * h * 4 + 4096 + 0x3FFFF) & ~0x3FFFFL;
  int user = 0, cdram = 0, known = mem_free(&user, &cdram) == 0;
  if ((size_t)((w + 7) & ~7u) * h * 4 <= SMALL_TEX && (!known || user > (int)RESERVE_USER + (1 << 20)) && (t = tex_in(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, w, h, clear))) return t;
  if (!known || cdram - need >= (long)RESERVE_CDRAM) t = tex_in(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, w, h, clear);
  if (t) return t;
  if (known && user - need < (long)RESERVE_USER) {
    // (no room: the parts not on screen give theirs back at once, and it's tried once more)
    static int again;
    if (!again && tex_no_room && tex_no_room()) { again = 1; t = tex_get(w, h, clear); again = 0; return t; }
    LOG("tex_new %ux%u: no room (user %d, cdram %d)\n", w, h, user, cdram);
    return NULL;
  }
  return tex_in(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, w, h, clear);
}
static vita2d_texture *tex_new(unsigned w, unsigned h) { return tex_get(w, h, 1); }
// (for one that's written whole before it's drawn: whatever was in that memory is still there)
static vita2d_texture *tex_raw(unsigned w, unsigned h) { return tex_get(w, h, 0); }
// The C heap the same way: room for `need` more bytes and still under 95% of it.
// (what it has never grown into yet is enough nearly always, and known at once. Adding up what's free
//  inside it (mallinfo) goes through every free piece, more of them the longer the app is used, with
//  everyone else's malloc waiting: six times a second, on the drawing thread. Now only when it has to)
static char *heap_start; // (where it began: main())
static int heap_room(size_t need) {
  static volatile size_t used;
  static volatile uint32_t used_at;
  size_t most = (size_t)_newlib_heap_size_user / 100 * 95;
  if (heap_start && (size_t)((char *)sbrk(0) - heap_start) + need <= most) return 1;
  uint32_t ms = (uint32_t)(sceKernelGetProcessTimeWide() / 1000);
  if (!used_at || ms - used_at > 500 || need > (24u << 20)) { used = (size_t)mallinfo().uordblks; used_at = ms ? ms : 1; }
  return used + need <= most;
}

#define NO_MEMORY "There isn't enough memory just now"
#define W 960
#define H 544
#define POOL_SIZE (4 * 1024 * 1024) // (vita2d's per-frame vertex pool: three frames' thirds, main())
#define DATA "ux0:data/LWDV00001"
// The header (one row of large buttons) and the floating tab bar tuck away while the Library or the
// Browser is scrolled down, and come back on the way up: chrome_hide goes 0 (shown) to 1 (tucked).
static float chrome_hide, chrome_target;
#define TOP_FULL (screen == S_LIBRARY ? 69 : screen == S_WEB || screen == S_MANGA || screen == S_COMICS ? 64 : 56) // (the Browser's and the Library's rows taller: room for bigger icons)
#define LB_H 51                                                   // (the Library's buttons in it: how high, and where their middle is)
#define LB_C (HDR_Y + 34.5f)
#define HDR_PAD ((TOP_FULL - 56) / 2) // (the 40 px buttons kept in the middle of a taller row)
#define TOP ((int)(TOP_FULL * (1 - chrome_hide) + 0.5f)) // (where the content starts)
#define HDR_Y (TOP - TOP_FULL)                            // (the header's own top: 0, or above the screen)
#define BAR ((int)(80 - 36 * chrome_hide))                // (the tab bar's room)
#define GAP 8
