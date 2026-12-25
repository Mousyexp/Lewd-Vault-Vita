// Animated GIFs in the Browser's full view: gifdec (third_party/gifdec.c, public domain; changed to take
// GIF87a and GIFs without a global colour table) reading the
// downloaded bytes from memory (its read/lseek/open/close mapped onto them here: a Vita file read per
// byte would be a system call each), frames decoded on a thread of their own, at the GIF's own pace,
// looping. Three textures in turn: the thread writes the one the GPU finished with two frames ago, then
// shows it. Compiled inside main.c (after the texture helpers, before screens/web.c).
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

// ----- gifdec over memory -----
typedef struct { const uint8_t *b; size_t n, pos; int used; } GdMem;
static GdMem gd_mem[8]; // (one playing, and as many threads as make thumbnails)
static pthread_mutex_t gd_mx = PTHREAD_MUTEX_INITIALIZER;
static int gd_mopen(const void *desc) {
  const GdMem *m = desc;
  pthread_mutex_lock(&gd_mx);
  int fd = -1;
  for (int k = 0; k < 8 && fd < 0; k++) if (!gd_mem[k].used) { gd_mem[k] = *m; gd_mem[k].pos = 0; gd_mem[k].used = 1; fd = k; }
  pthread_mutex_unlock(&gd_mx);
  return fd;
}
static ssize_t gd_mread(int fd, void *buf, size_t n) {
  if (fd < 0 || fd >= 8) return -1;
  GdMem *m = &gd_mem[fd];
  size_t left = m->pos < m->n ? m->n - m->pos : 0;
  if (n > left) { memset((uint8_t *)buf + left, 0, n - left); n = left; } // (past the end: zeros, as an ended GIF)
  memcpy(buf, m->b + m->pos, n);
  m->pos += n;
  return (ssize_t)n;
}
static off_t gd_mseek(int fd, off_t off, int whence) {
  if (fd < 0 || fd >= 8) return -1;
  GdMem *m = &gd_mem[fd];
  off_t at = whence == SEEK_SET ? off : whence == SEEK_CUR ? (off_t)m->pos + off : (off_t)m->n + off;
  if (at < 0) at = 0;
  m->pos = (size_t)at;
  return at;
}
static int gd_mclose(int fd) { if (fd >= 0 && fd < 8) { pthread_mutex_lock(&gd_mx); gd_mem[fd].used = 0; pthread_mutex_unlock(&gd_mx); } return 0; }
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
    for (size_t k = (size_t)w * h; k-- > 0;) { const uint8_t *s = px + k * 3; const uint8_t c[3] = {s[0], s[1], s[2]}; uint8_t *d = px + k * 4; d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = 255; } // (in place, from its end)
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

// ----- the player -----
typedef struct {
  uint8_t *bytes;
  GdMem mem;
  gd_GIF *gif;
  vita2d_texture *tex[3];
  uint8_t *rgb;
  volatile int run, front, frames; // (front: the texture to show, -1 none yet)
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
    int r = gd_get_frame(g->gif);
    if (r == 0) { if (!any) break; gd_rewind(g->gif); continue; } // (the end: round again)
    if (r < 0) break;
    any = 1;
    gd_render_frame(g->gif, g->rgb);
    vita2d_texture *t = g->tex[back];
    uint8_t *d = vita2d_texture_get_datap(t);
    unsigned stride = vita2d_texture_get_stride(t);
    if (g->tw == g->w && g->th_ == g->h) {
      for (int y = 0; y < g->h; y++) {
        const uint8_t *s = g->rgb + (size_t)y * g->w * 3;
        uint8_t *o = d + (size_t)y * stride;
        for (int x = 0; x < g->w; x++) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255; o += 4; s += 3; }
      }
    } else { // (a big one: shrunk, nearest pixel: fast, and the screen shows it smaller anyway)
      for (int y = 0; y < g->th_; y++) {
        const uint8_t *row = g->rgb + (size_t)(y * g->h / g->th_) * g->w * 3;
        uint8_t *o = d + (size_t)y * stride;
        for (int x = 0; x < g->tw; x++) { const uint8_t *s = row + (size_t)(x * g->w / g->tw) * 3; o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = 255; o += 4; }
      }
    }
    // (its own pace: a delay of 0 or 1 hundredths is shown as browsers do, a tenth of a second)
    int cs = g->gif->gce.delay;
    uint64_t now = sceKernelGetProcessTimeWide();
    // (asleep in short naps: closing waits for this thread, and a frame held for seconds kept the
    //  screen from answering that long)
    if (now > due && now - due > 500000) due = now; // (far behind, a pause: from now)
    while (due > now && g->run) { uint64_t nap = due - now; sceKernelDelayThread((SceUInt)(nap > 20000 ? 20000 : nap)); now = sceKernelGetProcessTimeWide(); }
    flag_set(g->front, back);
    g->frames++;
    back = (back + 1) % 3;
    due += (uint64_t)(cs < 2 ? 10 : cs) * 10000;
  }
  return NULL;
}
// Plays the GIF in bytes (copied); NULL when it isn't one, or is too big for the Vita to animate
static GifPlay *gif_play_open(const uint8_t *bytes, size_t n) {
  if (!bytes || n < 13 || memcmp(bytes, "GIF8", 4)) return NULL;
  int w = bytes[6] | bytes[7] << 8, h = bytes[8] | bytes[9] << 8;
  if (w < 1 || h < 1 || w > 4096 || h > 4096) { LOG("gif: %dx%d, too big\n", w, h); return NULL; }
  // (gifdec's canvas and frame, and the copy here: about 7 bytes a pixel, with the file. A big one on
  //  a full heap is shown still rather than leaving nothing for the rest)
  if (!heap_room((size_t)w * h * 8 + n + (8u << 20))) { LOG("gif: %dx%d, no room to animate\n", w, h); return NULL; }
  GifPlay *g = calloc(1, sizeof *g);
  if (!g) return NULL;
  g->bytes = malloc(n);
  g->rgb = malloc((size_t)w * h * 3 + 16);
  if (!g->bytes || !g->rgb) goto fail;
  memcpy(g->bytes, bytes, n);
  g->mem.b = g->bytes; g->mem.n = n;
  g->gif = gd_open_gif((const char *)&g->mem);
  if (!g->gif) { LOG("gif: gifdec couldn't read it\n"); goto fail; }
  g->w = g->gif->width; g->h = g->gif->height;
  {
    int big = g->w > g->h ? g->w : g->h;
    float sc = big > 1024 ? 1024.0f / big : 1;
    g->tw = (int)(g->w * sc); g->th_ = (int)(g->h * sc);
    if (g->tw < 1) g->tw = 1;
    if (g->th_ < 1) g->th_ = 1;
  }
  make_room((size_t)g->tw * g->th_ * 4 * 3 + (4u << 20)); // (three frames' room first)
  for (int k = 0; k < 3; k++) { g->tex[k] = tex_raw(g->tw, g->th_); if (!g->tex[k]) { LOG("gif: no room for its frames\n"); goto fail; } }
  g->front = -1; g->run = 1;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 64 * 1024);
  g->th_on = pthread_create(&g->th, &at, gif_main, g) == 0;
  if (!g->th_on) goto fail;
  return g;
fail:
  if (g->gif) gd_close_gif(g->gif);
  for (int k = 0; k < 3; k++) if (g->tex[k]) free_later(g->tex[k]);
  free(g->bytes); free(g->rgb); free(g);
  return NULL;
}
// (the picture to show now: NULL until the first frame is decoded)
static vita2d_texture *gif_play_frame(GifPlay *g) { const int k = g ? flag_get(g->front) : -1; return k >= 0 ? g->tex[k] : NULL; }
static void gif_play_close(GifPlay *g) {
  if (!g) return;
  g->run = 0;
  if (g->th_on) pthread_join(g->th, NULL);
  gd_close_gif(g->gif);
  for (int k = 0; k < 3; k++) if (g->tex[k]) free_later(g->tex[k]);
  free(g->bytes); free(g->rgb); free(g);
}
