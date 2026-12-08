// gifdec (src/third_party/gifdec.c) as the app runs it, from memory (src/app/gifplay.c maps its file
// calls onto a buffer the same way): saved GIFs decode to the right pixels, and broken copies of them
// (cut short, bytes changed) end or fail without reading or writing out of bounds (run it under ASan).
//   cc tests/gif_test.c -o gif_test && ./gif_test tests/gif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct { const uint8_t *b; size_t n, pos; } Mem;
static Mem mem;
static int m_open(const void *d) { mem = *(const Mem *)d; mem.pos = 0; return 3; }
static ssize_t m_read(int fd, void *buf, size_t n) {
  (void)fd;
  size_t left = mem.pos < mem.n ? mem.n - mem.pos : 0;
  if (n > left) { memset((uint8_t *)buf + left, 0, n - left); n = left; }
  memcpy(buf, mem.b + mem.pos, n);
  mem.pos += n;
  return (ssize_t)n;
}
static off_t m_seek(int fd, off_t off, int whence) {
  (void)fd;
  off_t at = whence == SEEK_SET ? off : whence == SEEK_CUR ? (off_t)mem.pos + off : (off_t)mem.n + off;
  if (at < 0) at = 0;
  mem.pos = (size_t)at;
  return at;
}
static int m_close(int fd) { (void)fd; return 0; }
#define open(f, fl) m_open((const void *)(f))
#define read(fd, b, n) m_read((fd), (b), (n))
#define lseek(fd, o, w) m_seek((fd), (o), (w))
#define close(fd) m_close(fd)
#define fprintf(...) ((void)0) // (gifdec's own complaints: not wanted 40,000 times)
#include "../src/third_party/gifdec.c"
#undef open
#undef read
#undef lseek
#undef close
#undef fprintf

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *slurp(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(len > 0 ? (size_t)len : 1);
  *n = b ? fread(b, 1, (size_t)len, f) : 0;
  fclose(f);
  return b;
}
// Decodes every frame (at most 64); returns the frames read, -1 when it wouldn't open. The last frame's
// pixels in *rgb (the caller frees it) when rgb isn't NULL.
static int decode(const uint8_t *b, size_t n, uint8_t **rgb, int *w, int *h) {
  Mem m = {b, n, 0};
  gd_GIF *g = gd_open_gif((const char *)&m);
  if (!g) return -1;
  // (the app's own guard, gif_play_open: none bigger than the heap allows; here, a few megapixels)
  if ((size_t)g->width * g->height > (4u << 20)) { gd_close_gif(g); return -1; }
  uint8_t *px = malloc((size_t)g->width * g->height * 3 + 1);
  int frames = 0;
  while (px && frames < 64) {
    int r = gd_get_frame(g);
    if (r <= 0) break;
    gd_render_frame(g, px);
    frames++;
  }
  if (w) *w = g->width;
  if (h) *h = g->height;
  gd_close_gif(g);
  if (rgb) *rgb = px; else free(px);
  return frames;
}
static void px_is(const uint8_t *rgb, int w, int x, int y, int r, int g, int b, const char *what) {
  const uint8_t *p = rgb + ((size_t)y * w + x) * 3;
  CHECK(p[0] == r && p[1] == g && p[2] == b, "%s: (%d,%d) is %d,%d,%d, not %d,%d,%d", what, x, y, p[0], p[1], p[2], r, g, b);
}
static unsigned rs = 12345;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/gif";
  int iters = argc > 2 ? atoi(argv[2]) : 3000;
  char path[512];
  const char *names[] = {"anim", "interlaced", "noise"};
  for (int k = 0; k < 3; k++) {
    snprintf(path, sizeof path, "%s/%s.gif", dir, names[k]);
    size_t n = 0;
    uint8_t *b = slurp(path, &n);
    CHECK(b && n > 13, "%s: not read", path);
    if (!b) continue;
    uint8_t *rgb = NULL;
    int w = 0, h = 0, frames = decode(b, n, &rgb, &w, &h);
    // the right pixels
    if (k == 0) {
      CHECK(frames == 3, "anim: %d frames, not 3", frames);
      px_is(rgb, w, 24, 9, 0, 0, 255, "anim's last frame");
      px_is(rgb, w, 2, 25, 255, 255, 255, "anim's background");
    } else {
      CHECK(frames == 1, "%s: %d frames, not 1", names[k], frames);
      snprintf(path, sizeof path, "%s/%s.rgb", dir, names[k]);
      size_t en = 0;
      uint8_t *want = slurp(path, &en);
      CHECK(want && rgb && en == (size_t)w * h * 3 && !memcmp(want, rgb, en), "%s: not the pixels Pillow reads", names[k]);
      free(want);
    }
    free(rgb);
    // broken copies: cut short at every length, then bytes changed (none may crash; ASan says if one strays)
    for (size_t cut = 0; cut < n; cut += n > 600 ? n / 600 : 1) decode(b, cut, NULL, NULL, NULL);
    uint8_t *c = malloc(n);
    for (int it = 0; it < iters; it++) {
      memcpy(c, b, n);
      int changes = 1 + rnd() % 8;
      for (int j = 0; j < changes; j++) {
        // (mostly past the header, where the codes are; sometimes the sizes and flags too)
        size_t at = rnd() % 4 ? 13 + rnd() % (n - 13) : rnd() % n;
        c[at] = rnd() % 3 ? (uint8_t)rnd() : (uint8_t)(c[at] ^ (1u << (rnd() % 8)));
      }
      decode(c, n, NULL, NULL, NULL);
    }
    free(c);
    free(b);
  }
  if (fails) { printf("gif: %d failed\n", fails); return 1; }
  printf("gif: all passed\n");
  return 0;
}
