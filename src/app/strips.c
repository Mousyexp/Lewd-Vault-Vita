// The row of small frames over a video's bar as it's moved along (screens/video_controls.c draws it), kept on the memory
// card: seven frames, one from the middle of each seventh of the video, side by side in one JPEG, encrypted for an
// Untraceable vault. The Library's are made beforehand, by who makes its moving previews (loops.c): a new video's with its
// preview, the others' once those in sight have theirs. So all seven are there as the video opens. One that's streamed can't
// be looked through beforehand: its frames are taken as it plays or is moved along, and those are kept for the next time.
// (part of main.c's one translation unit: #included there, in order; see main.c)
enum { VS_N = 7, VS_W = 112, VS_H = 64, VS_ROW = VS_N * VS_W, VS_ALL = (1 << VS_N) - 1 };
typedef struct { char magic[4]; uint32_t have; } StripHead; // (which of the seven are in it; then the JPEG)
#define STRIP_MAGIC "LVS1"
static void strip_path(uint64_t name, char *out, size_t cap) { lv_keep_path(&STRIPS, name, ".lvs", out, cap); }
static unsigned strip_head(const char *path, const uint8_t *key) { // (which are kept there; 0: nothing)
  LvFile f;
  StripHead h;
  if (!on_card(path) || lv_open(&f, path, key) != 0) return 0;
  const int ok = lv_read_at(&f, 0, &h, sizeof h) == sizeof h && !memcmp(h.magic, STRIP_MAGIC, 4);
  lv_close(&f);
  return ok ? h.have & VS_ALL : 0;
}
static int strip_write(uint64_t name, const uint8_t *key, uint8_t *rgba, unsigned have) {
  char to[200];
  size_t n = 0;
  uint8_t *j = lv_encode_jpeg(&(LvPixels){.rgba = rgba, .w = VS_ROW, .h = VS_H}, 88, &n), *b = j ? malloc(sizeof(StripHead) + n) : NULL;
  int ok = 0;
  if (b) {
    StripHead h = {STRIP_MAGIC, have};
    memcpy(b, &h, sizeof h); memcpy(b + sizeof h, j, n);
    strip_path(name, to, sizeof to);
    ok = lv_write_all(to, key, b, sizeof h + n) == 0;
    if (!ok) { lv_keep_folder(&STRIPS, name); ok = lv_write_all(to, key, b, sizeof h + n) == 0; }
  }
  free(b); free(j);
  return ok;
}
// (its pixels, VS_ROW by VS_H, malloc'd; NULL: it isn't there)
static uint8_t *strip_read(uint64_t name, const uint8_t *key, unsigned *have) {
  char from[200];
  size_t n = 0;
  LvPixels px = {0};
  strip_path(name, from, sizeof from);
  uint8_t *b = on_card(from) ? lv_read_all(from, key, &n) : NULL;
  StripHead h;
  *have = 0;
  if (b && n > sizeof h) {
    memcpy(&h, b, sizeof h);
    if (!memcmp(h.magic, STRIP_MAGIC, 4) && lv_decode(b + sizeof h, n - sizeof h, VS_ROW, VS_H, &px) == 0 && px.w == VS_ROW && px.h == VS_H) *have = h.have & VS_ALL;
  }
  free(b);
  if (*have) return px.rgba;
  free(px.rgba);
  return NULL;
}
// All seven of a video, each from near the middle of its seventh, looked through without playing it: the thread's that makes
// the previews. A long one is gone through by its key frames; a short one, or one with few of them, decoded from one place to
// the next: going back for each would have it decoded from its start seven times over.
// 1: they're on the card (or it's too short for them); 0: it can't be had; -1: stopped, or not now
static int strip_make(const char *path, uint64_t name, const uint8_t *key, volatile int *stop) {
  char to[200];
  strip_path(name, to, sizeof to);
  if (strip_head(to, key) == VS_ALL) return 1;
  LvVideo *v = *stop ? NULL : lv_video_open_pictures(path, key, NULL, stop);
  if (!v) return *stop ? -1 : 0;
  const uint64_t d = lv_video_duration(v);
  const int turn = lv_video_turned(v), vw = turn ? lv_video_height(v) : lv_video_width(v), vh = turn ? lv_video_width(v) : lv_video_height(v);
  if (d < 4000 || vw < 16 || vh < 16) { lv_video_close(v); return 1; }
  // (each fills its place, cut at the sides or at the top and bottom)
  int w = VS_W, h = VS_H;
  if ((float)vw / vh > (float)VS_W / VS_H) w = ((int)((float)VS_H * vw / vh) + 3) & ~3; else h = ((int)((float)VS_W * vh / vw) + 3) & ~3;
  if (w > 1024) w = 1024;
  if (h > 1024) h = 1024;
  const size_t one = (size_t)w * h;
  uint8_t *yuv = malloc(one * (turn ? 6 : 3));
  uint32_t *row = calloc((size_t)VS_ROW * VS_H, 4);
  const LvSmall small = {yuv, yuv + one, yuv + 2 * one, w, h}, lies = {yuv + 3 * one, yuv + 4 * one, yuv + 5 * one, h, w};
  unsigned have = 0;
  int few = d < 40000; // (few key frames)
  int64_t at = -1, last = -1; // (where it is, and where the last of them was taken)
  for (int k = 0; k < VS_N && yuv && row && !*stop; k++) {
    const int64_t mid = (int64_t)(d * (2 * k + 1) / (2 * VS_N)), near = mid - (int64_t)(d / (VS_N * 4));
    const uint64_t began = sceKernelGetProcessTimeWide();
    int got = 0, hd = 0, full = 0, new = 0;
    if (!few) lv_video_seek(v, mid);
    while (!*stop && sceKernelGetProcessTimeWide() - began < 6000000) {
      got = lv_video_next(v, 30, &at);
      if (got < 0) break;
      if (!got) continue;
      new = 1;
      if (!few && at <= last) few = 1; // (back before the one it has: from here on straight through)
      if (at >= near) break;
    }
    if (got < 0 && !few) { few = 1; at = -1; } // (it can't be gone about in: what comes from here on)
    if (!new || at <= last || lv_video_small(v, turn ? &lies : &small, &hd, &full) != 0) { if (got < 0) break; continue; }
    last = at;
    if (turn) lv_small_turn(&lies, &small, turn);
    const int rv = hd ? 459 : 409, gu = hd ? 55 : 100, gv = hd ? 136 : 208, bu = hd ? 541 : 516, x0 = (w - VS_W) / 2, y0 = (h - VS_H) / 2;
    for (int y = 0; y < VS_H; y++) for (int x = 0; x < VS_W; x++) {
      const size_t i = (size_t)(y0 + y) * w + (x0 + x);
      const int Y = full ? small.y[i] * 256 + 128 : 298 * (small.y[i] - 16) + 128, U = small.u[i] - 128, V = small.v[i] - 128;
      const int r = (Y + rv * V) >> 8, g = (Y - gu * U - gv * V) >> 8, b = (Y + bu * U) >> 8;
      row[y * VS_ROW + k * VS_W + x] = 0xFF000000u | (uint32_t)(b < 0 ? 0 : b > 255 ? 255 : b) << 16 | (uint32_t)(g < 0 ? 0 : g > 255 ? 255 : g) << 8 | (uint32_t)(r < 0 ? 0 : r > 255 ? 255 : r);
    }
    have |= 1u << k;
  }
  lv_video_close(v);
  const int r = *stop ? -1 : have && strip_write(name, key, (uint8_t *)row, have);
  free(yuv); free(row);
  return r;
}

// ----- those of the one that plays: read as it opens, and what's new of them written -----
typedef struct { uint64_t name; uint8_t key[32]; int has_key; unsigned have; uint8_t *px; } StripJob;
static StripJob *volatile strip_in; // (read: for the drawing thread)
static void strip_over(StripJob *j) { if (j) { memset(j->key, 0, sizeof j->key); free(j->px); free(j); } }
static void *strip_read_main(void *arg) {
  StripJob *j = arg;
  j->px = strip_read(j->name, j->has_key ? j->key : NULL, &j->have);
  strip_over(__atomic_exchange_n(&strip_in, j, __ATOMIC_ACQ_REL)); // (one that nobody took)
  return NULL;
}
static void *strip_write_main(void *arg) {
  StripJob *j = arg;
  strip_write(j->name, j->has_key ? j->key : NULL, j->px, j->have);
  strip_over(j);
  return NULL;
}
static int strip_job(void *(*what)(void *), uint64_t name, const uint8_t *key, uint8_t *px, unsigned have) { // (px: the job's from here on)
  StripJob *j = calloc(1, sizeof *j);
  if (!j) { free(px); return 0; }
  j->name = name; j->px = px; j->have = have;
  if ((j->has_key = key != NULL)) memcpy(j->key, key, 32);
  if (aside(what, j, 128)) return 1;
  strip_over(j);
  return 0;
}
