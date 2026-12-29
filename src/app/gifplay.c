// Animated GIFs, and WebP pictures that move (media/webpanim.h: some sites make those of their GIFs), in the full views
// (the Library's: those without a preview clip) and on their cards (loops.c). GIFs: gifdec
// (third_party/gifdec.c, public domain; changed to take GIF87a and GIFs without a global colour table) reading the
// file's bytes from memory (its read/lseek/open/close mapped onto them here: a Vita file read per
// byte would be a system call each), frames decoded on a thread of their own, at the GIF's own pace,
// looping. Three textures in turn: the thread writes the one the GPU finished with two frames ago, then
// shows it. Compiled inside main.c (after the texture helpers, before app/loops.c).
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

// ----- gifdec over memory -----
typedef struct { const uint8_t *b; size_t n, pos; int used; } GdMem;
enum { GD_MEMS = 16 };
static GdMem gd_mem[GD_MEMS]; // (one playing in each full view, those closing, and as many threads as make thumbnails)
static pthread_mutex_t gd_mx = PTHREAD_MUTEX_INITIALIZER;
static int gd_mopen(const void *desc) {
  const GdMem *m = desc;
  pthread_mutex_lock(&gd_mx);
  int fd = -1;
  for (int k = 0; k < GD_MEMS && fd < 0; k++) if (!gd_mem[k].used) { gd_mem[k] = *m; gd_mem[k].pos = 0; gd_mem[k].used = 1; fd = k; }
  pthread_mutex_unlock(&gd_mx);
  return fd;
}
static ssize_t gd_mread(int fd, void *buf, size_t n) {
  if (fd < 0 || fd >= GD_MEMS) return -1;
  GdMem *m = &gd_mem[fd];
  size_t left = m->pos < m->n ? m->n - m->pos : 0;
  if (n > left) { memset((uint8_t *)buf + left, 0, n - left); n = left; } // (past the end: zeros, as an ended GIF)
  memcpy(buf, m->b + m->pos, n);
  m->pos += n;
  return (ssize_t)n;
}
static off_t gd_mseek(int fd, off_t off, int whence) {
  if (fd < 0 || fd >= GD_MEMS) return -1;
  GdMem *m = &gd_mem[fd];
  off_t at = whence == SEEK_SET ? off : whence == SEEK_CUR ? (off_t)m->pos + off : (off_t)m->n + off;
  if (at < 0) at = 0;
  m->pos = (size_t)at;
  return at;
}
static int gd_mclose(int fd) { if (fd >= 0 && fd < GD_MEMS) { pthread_mutex_lock(&gd_mx); gd_mem[fd].used = 0; pthread_mutex_unlock(&gd_mx); } return 0; }
#define open(f, fl) gd_mopen((const void *)(f))
#define read(fd, b, n) gd_mread((fd), (b), (n))
#define lseek(fd, o, w) gd_mseek((fd), (o), (w))
#define close(fd) gd_mclose(fd)
// (gifdec reads into locals without checking the count; gd_mread above always fills what's asked,
//  zeros past the end, so GCC's "may be used uninitialized" there can't happen)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#include "../third_party/gifdec.c"
#pragma GCC diagnostic pop
#undef open
#undef read
#undef lseek
#undef close

// ----- its first frame, as a picture (many sites' previews of a GIF are GIFs themselves) -----
static int gif_size(const uint8_t *b, size_t n, int *w, int *h) {
  if (!b || n < 13 || memcmp(b, "GIF8", 4)) return 0;
  *w = b[6] | b[7] << 8; *h = b[8] | b[9] << 8;
  return *w > 0 && *h > 0;
}
// (its colours three bytes each, as gifdec gives them, made four: in place, from the end)
static void gif_widen(uint8_t *px, size_t n) { while (n-- > 0) { const uint8_t *s = px + n * 3; const uint8_t c[3] = {s[0], s[1], s[2]}; uint8_t *d = px + n * 4; d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = 255; } }
// Fitted inside max_w x max_h, as lv_decode. 0 on success
static int gif_still(const uint8_t *b, size_t n, int max_w, int max_h, LvPixels *out) {
  int w, h, r = -1;
  if (!gif_size(b, n, &w, &h) || w > 4096 || h > 4096 || !heap_room((size_t)w * h * 12 + (4u << 20))) return -1;
  const GdMem m = {b, n, 0, 0};
  gd_GIF *g = gd_open_gif((const char *)&m);
  if (!g) return -1;
  uint8_t *px = malloc((size_t)w * h * 4 + 16);
  if (px && gd_get_frame(g) == 1) {
    gd_render_frame(g, px);
    gif_widen(px, (size_t)w * h);
    const float sc = fminf(1, fminf(max_w / (float)w, max_h / (float)h));
    int ow = (int)(w * sc + 0.5f), oh = (int)(h * sc + 0.5f);
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    if (ow == w && oh == h) { *out = (LvPixels){.rgba = px, .w = w, .h = h}; px = NULL; r = 0; }
    else {
      uint8_t *o = malloc((size_t)ow * oh * 4);
      if (o && lv_shrink(px, (size_t)w * 4, w, h, o, (size_t)ow * 4, ow, oh) == 0) { *out = (LvPixels){.rgba = o, .w = ow, .h = oh}; r = 0; }
      else free(o);
    }
  }
  free(px);
  gd_close_gif(g);
  return r;
}

// ----- either of the two, a picture at a time -----
typedef struct { GdMem mem; gd_GIF *gif; LvWebpAnim *webp; int w, h, ms; uint8_t *rgb; } Anim; // (ms: how long the one just read stands; rgb: a GIF's picture is written there)
static int anim_size(const uint8_t *b, size_t n, int *w, int *h) { return gif_size(b, n, w, h) || lv_webp_moves(b, n, w, h); }
// (its memory: gifdec's canvas and frame, and the picture made of them; a WebP's canvas, and what lies over it)
static size_t anim_needs(int w, int h) { return (size_t)w * h * 8; }
static void anim_close(Anim *a) { if (a->gif) gd_close_gif(a->gif); lv_webpa_close(a->webp); free(a->rgb); memset(a, 0, sizeof *a); }
static int anim_open(Anim *a, const uint8_t *b, size_t n) { // (b: the caller's, for as long as it's open; a stays where it is)
  memset(a, 0, sizeof *a);
  if (!anim_size(b, n, &a->w, &a->h) || a->w > 4096 || a->h > 4096) return 0;
  if (memcmp(b, "GIF8", 4)) a->webp = lv_webpa_open(b, n);
  else {
    a->mem.b = b; a->mem.n = n;
    if ((a->gif = gd_open_gif((const char *)&a->mem))) { a->w = a->gif->width; a->h = a->gif->height; a->rgb = malloc((size_t)a->w * a->h * 3 + 16); }
  }
  if (a->webp || (a->gif && a->rgb)) return 1;
  anim_close(a);
  return 0;
}
// 1: the next one; 0: there's none after the last; -1: it can't be read
static int anim_next(Anim *a) {
  if (a->webp) { const int r = lv_webpa_next(a->webp); a->ms = r > 0 ? r : 0; return r > 0 ? 1 : r; }
  const int r = gd_get_frame(a->gif), cs = a->gif->gce.delay;
  a->ms = cs < 2 ? 100 : cs * 10; // (a delay of 0 or 1 hundredths is shown as browsers do, a tenth of a second)
  return r;
}
static void anim_again(Anim *a) { if (a->webp) lv_webpa_rewind(a->webp); else gd_rewind(a->gif); }
// (its pixels, *each bytes for one: 3, or 4. A GIF's are made here)
static const uint8_t *anim_px(Anim *a, int *each) {
  *each = a->webp ? 4 : 3;
  if (a->webp) return lv_webpa_px(a->webp);
  gd_render_frame(a->gif, a->rgb);
  return a->rgb;
}

// A GIF's file from the card, whole, as long as *now is what it was. NULL: it isn't, it can't be read, or it's too big
static uint8_t *gif_bytes(const char *path, const uint8_t *key, size_t *n, const volatile int *now, int is) {
  LvFile f;
  uint8_t *b = NULL;
  size_t at = 0, got = 1;
  if (!on_card(path) || lv_open_direct(&f, path, key) != 0) return NULL;
  if (f.len >= 13 && f.len < 64u << 20 && heap_room((size_t)f.len + (24u << 20)) && (b = malloc((size_t)f.len + 1))) {
    while (at < f.len && got && *now == is) at += got = lv_read_at(&f, at, b + at, f.len - at < 1u << 20 ? (size_t)f.len - at : 1u << 20);
    if (at < f.len) { free(b); b = NULL; }
  }
  lv_close(&f);
  *n = at;
  return b;
}

// ----- the player -----
typedef struct {
  uint8_t *bytes;
  Anim a;
  vita2d_texture *tex[3];
  volatile int run, front, frames; // (front: the texture to show, -1 none yet)
  volatile int hold, over;         // (it stands still; its thread's through)
  int w, h;   // (the GIF's own size)
  int tw, th_; // (the textures': at most 1024 a side, a big one shrunk)
  pthread_t th;
  int th_on;
} GifPlay;
static void *gif_main(void *arg) {
  GifPlay *g = arg;
  pin_to_core(2);
  uint64_t due = sceKernelGetProcessTimeWide();
  int back = 0, any = 0;
  while (g->run) {
    if (g->hold) { sceKernelDelayThread(16000); continue; }
    int r = anim_next(&g->a), each;
    // (the end: round again. One that breaks off, or can't be read from somewhere on: as much of it as there is)
    if (r == 0 || (r < 0 && any > 1 && g->a.webp)) { if (!any) break; any = 0; anim_again(&g->a); continue; }
    if (r < 0) break;
    any++;
    const uint8_t *px = anim_px(&g->a, &each);
    vita2d_texture *t = g->tex[back];
    uint8_t *d = vita2d_texture_get_datap(t);
    unsigned stride = vita2d_texture_get_stride(t);
    if (g->tw == g->w && g->th_ == g->h) {
      for (int y = 0; y < g->h; y++) {
        const uint8_t *s = px + (size_t)y * g->w * each;
        uint8_t *o = d + (size_t)y * stride;
        if (each == 4) { memcpy(o, s, (size_t)g->w * 4); continue; }
        for (int x = 0; x < g->w; x++) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255; o += 4; s += 3; }
      }
    } else { // (a big one: shrunk, nearest pixel: fast, and the screen shows it smaller anyway)
      for (int y = 0; y < g->th_; y++) {
        const uint8_t *row = px + (size_t)(y * g->h / g->th_) * g->w * each;
        uint8_t *o = d + (size_t)y * stride;
        for (int x = 0; x < g->tw; x++) { const uint8_t *s = row + (size_t)(x * g->w / g->tw) * each; o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255; o += 4; }
      }
    }
    uint64_t now = sceKernelGetProcessTimeWide();
    // (asleep in short naps: closing waits for this thread, and a frame held for seconds kept the
    //  screen from answering that long)
    if (now > due && now - due > 500000) due = now; // (far behind, a pause: from now)
    while (due > now && g->run) { uint64_t nap = due - now; sceKernelDelayThread((SceUInt)(nap > 20000 ? 20000 : nap)); now = sceKernelGetProcessTimeWide(); }
    flag_set(g->front, back);
    g->frames++;
    back = (back + 1) % 3;
    due += (uint64_t)g->a.ms * 1000; // (its own pace)
  }
  flag_set(g->over, 1);
  return NULL;
}
// The GIF (or the WebP that moves) in bytes, which it keeps (or frees), made ready by a thread: all but its textures. NULL when it isn't one, or is
// too big for the Vita to animate
static GifPlay *gif_play_ready(uint8_t *bytes, size_t n) {
  int w = 0, h = 0;
  GifPlay *g = NULL;
  // (a big one on a full heap is shown still rather than leaving nothing for the rest)
  const int ok = anim_size(bytes, n, &w, &h) && heap_room(anim_needs(w, h) + (8u << 20)) && (g = calloc(1, sizeof *g)) && anim_open(&g->a, bytes, n);
  if (!ok) { if (w) LOG("gif: %dx%d, not to be animated\n", w, h); free(g); free(bytes); return NULL; }
  g->bytes = bytes;
  g->w = g->a.w; g->h = g->a.h;
  const int big = g->w > g->h ? g->w : g->h;
  const float sc = big > 1024 ? 1024.0f / big : 1;
  g->tw = (int)(g->w * sc); g->th_ = (int)(g->h * sc);
  if (g->tw < 1) g->tw = 1;
  if (g->th_ < 1) g->th_ = 1;
  return g;
}
static void gif_free(GifPlay *g) {
  if (!g) return;
  if (g->th_on) pthread_join(g->th, NULL);
  anim_close(&g->a);
  for (int k = 0; k < 3; k++) if (g->tex[k]) free_later(g->tex[k]);
  free(g->bytes); free(g);
}
// ... and begun, by the drawing thread. NULL: there's no room for it (it's let go of)
static GifPlay *gif_play_go(GifPlay *g) {
  if (!g) return NULL;
  make_room((size_t)g->tw * g->th_ * 4 * 3 + (4u << 20)); // (three frames' room first)
  for (int k = 0; k < 3; k++) if (!(g->tex[k] = tex_raw(g->tw, g->th_))) { LOG("gif: no room for its frames\n"); gif_free(g); return NULL; }
  g->front = -1; g->run = 1;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 64 * 1024);
  g->th_on = pthread_create(&g->th, &at, gif_main, g) == 0;
  pthread_attr_destroy(&at);
  if (!g->th_on) { gif_free(g); return NULL; }
  return g;
}
// (the picture to show now: NULL until the first frame is decoded)
static vita2d_texture *gif_play_frame(GifPlay *g) { const int k = g ? flag_get(g->front) : -1; return k >= 0 ? g->tex[k] : NULL; }
// (closed: its thread may be at a picture still, or asleep until the next. The screen doesn't wait for that)
static GifPlay *gif_ending[8];
static void gif_reap(void) { for (int k = 0; k < 8; k++) if (gif_ending[k] && flag_get(gif_ending[k]->over)) { gif_free(gif_ending[k]); gif_ending[k] = NULL; } }
static void gif_play_close(GifPlay *g) {
  if (!g) return;
  g->run = 0;
  for (int k = 0; k < 8; k++) if (!gif_ending[k]) { gif_ending[k] = g; return; }
  gif_free(g);
}
