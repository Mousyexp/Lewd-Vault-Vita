// A video that came in pieces kept as an MP4 (src/media/remux.c): remux_test DIR, after hls_test DIR. What's in it is what was
// in the pieces, picture by picture; its bytes are the same however they're read; and it gives up when it's told to, when what
// it reads from fails, or when that makes no sense.
#include "../src/media/remux.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("remux: line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
typedef struct { uint8_t *b; int64_t n, fails, reads; } Src;
static int64_t src_read(void *u, int64_t at, uint8_t *b, int n) {
  Src *s = u;
  if (s->fails && ++s->reads >= s->fails) return -1;
  if (at >= s->n) return 0;
  if (n > s->n - at) n = (int)(s->n - at);
  memcpy(b, s->b + at, (size_t)n);
  return n;
}
typedef struct { int pics, snd, w, h; double first[2], last[2]; uint64_t sum[2]; } Tells;
static Tells tells(const char *p) { // (what's in it: how many of each, when, and what's in them)
  Tells t = {.first = {1e9, 1e9}};
  AVFormatContext *f = NULL;
  AVPacket *k = av_packet_alloc();
  int back = 0;
  if (avformat_open_input(&f, p, NULL, NULL) < 0 || avformat_find_stream_info(f, NULL) < 0) { CHECK(0, "%s doesn't open", p); av_packet_free(&k); return t; }
  double was[2] = {-1e9, -1e9};
  while (av_read_frame(f, k) >= 0) {
    const AVStream *s = f->streams[k->stream_index];
    const int a = s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO;
    const double at = (double)k->pts * av_q2d(s->time_base), dts = (double)k->dts * av_q2d(s->time_base);
    if (a) t.snd++; else { t.pics++; t.w = s->codecpar->width; t.h = s->codecpar->height; }
    if (at < t.first[a]) t.first[a] = at;
    if (at > t.last[a]) t.last[a] = at;
    back += dts <= was[a];
    was[a] = dts;
    if (a && !memcmp(p + strlen(p) - 3, "mp4", 3)) for (int i = 0; i < k->size; i++) t.sum[1] = t.sum[1] * 31 + k->data[i];
    else if (a) for (int i = k->data[1] & 1 ? 7 : 9; i < k->size; i++) t.sum[1] = t.sum[1] * 31 + k->data[i]; // (each with a header of its own there)
    av_packet_unref(k);
  }
  CHECK(!back, "%s: %d times back", p, back);
  avformat_close_input(&f);
  av_packet_free(&k);
  return t;
}
static uint64_t shown(const char *p, int *n) { // (every picture decoded)
  AVFormatContext *f = NULL;
  uint64_t sum = 0;
  *n = 0;
  if (avformat_open_input(&f, p, NULL, NULL) < 0 || avformat_find_stream_info(f, NULL) < 0) return 0;
  const int v = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  AVCodecContext *x = avcodec_alloc_context3(avcodec_find_decoder(f->streams[v]->codecpar->codec_id));
  avcodec_parameters_to_context(x, f->streams[v]->codecpar);
  avcodec_open2(x, NULL, NULL);
  AVPacket *k = av_packet_alloc();
  AVFrame *o = av_frame_alloc();
  for (int over = 0; !over;) {
    if (av_read_frame(f, k) < 0) { avcodec_send_packet(x, NULL); over = 1; }
    else { if (k->stream_index == v) avcodec_send_packet(x, k); av_packet_unref(k); }
    while (!avcodec_receive_frame(x, o)) { ++*n; for (int y = 0; y < o->height; y++) for (int i = 0; i < o->width; i += 3) sum = sum * 31 + o->data[0][y * o->linesize[0] + i]; }
  }
  av_frame_free(&o); av_packet_free(&k);
  avcodec_free_context(&x);
  avformat_close_input(&f);
  return sum;
}
int main(int argc, char **argv) {
  char in[600], out[600];
  const char *why = NULL;
  Src s = {0};
  if (argc < 2) return 2;
  av_log_set_level(AV_LOG_QUIET);
  snprintf(in, sizeof in, "%s/hls_out.ts", argv[1]);
  snprintf(out, sizeof out, "%s/hls_out.mp4", argv[1]);
  FILE *f = fopen(in, "rb");
  if (!f) { printf("remux: no %s\n", in); return 1; }
  fseek(f, 0, SEEK_END); s.n = ftell(f); fseek(f, 0, SEEK_SET);
  s.b = malloc((size_t)s.n + 1);
  if (fread(s.b, 1, (size_t)s.n, f) != (size_t)s.n) return 1;
  fclose(f);
  volatile int stop = 0;
  LvRemux *r = lv_remux_open(src_read, &s, s.n, &stop, &why);
  CHECK(r, "%s", why);
  if (!r) return 1;
  const int64_t size = lv_remux_size(r);
  uint8_t *a = malloc((size_t)size + 1), *b = malloc((size_t)size + 1);
  int64_t at = 0;
  for (int k; (k = lv_remux_read(r, at, a + at, size - at < 65536 ? (int)(size - at) : 65536)) > 0;) at += k;
  CHECK(at == size && !lv_remux_read(r, size, b, 1) && size < s.n && !memcmp(a + 4, "ftyp", 4), "%d of %d bytes", (int)at, (int)size);
  f = fopen(out, "wb"); fwrite(a, 1, (size_t)size, f); fclose(f);
  const Tells x = tells(in), y = tells(out);
  int nx, ny;
  const uint64_t sx = shown(in, &nx), sy = shown(out, &ny);
  CHECK(x.pics == 360 && y.pics == x.pics && y.snd == x.snd && y.snd > 500 && y.sum[1] == x.sum[1] && y.w == 338 && y.h == 180, "%d pictures and %d of its sound, of %d and %d", y.pics, y.snd, x.pics, x.snd);
  CHECK(nx == ny && sx == sy, "%d pictures, not the same as the %d there were", ny, nx);
  CHECK(y.first[0] >= 0 && y.first[0] < 0.1 && y.first[1] >= 0 && y.first[1] < 0.1, "it begins at %.3f, its sound at %.3f", y.first[0], y.first[1]);
  CHECK(y.last[0] - y.first[0] > 11.9 && ((x.first[1] - x.first[0]) - (y.first[1] - y.first[0])) < 0.002 && ((x.first[1] - x.first[0]) - (y.first[1] - y.first[0])) > -0.002, "its sound isn't where it was beside the pictures");
  // (anywhere in it, in any order, as whoever looks at its header and its index does)
  srand(5);
  for (int k = 0; k < 60; k++) {
    const int64_t from = rand() % size;
    int n = rand() % 9000 + 1;
    const int got = lv_remux_read(r, from, b, n);
    if (n > size - from) n = (int)(size - from);
    CHECK(got == n && !memcmp(b, a + from, (size_t)n), "%d bytes from %d on aren't what they were", n, (int)from);
  }
  stop = 1;
  CHECK(lv_remux_read(r, 100, b, 5000) < 0, "stopped, and it goes on");
  lv_remux_close(r);
  why = NULL;
  CHECK(!(r = lv_remux_open(src_read, &s, s.n, &stop, &why)) && why, "stopped, and it's opened");
  lv_remux_close(r);
  stop = 0;
  for (int k = 1; k < 3; k++) { s.fails = k; s.reads = 0; CHECK(!(r = lv_remux_open(src_read, &s, s.n, &stop, &why)), "what it's read from fails the %d. time, and it's opened", k); lv_remux_close(r); }
  s.fails = s.reads = 0;
  for (int k = 0; k < 40; k++) { // (cut short, or with bytes gone wrong: made or not, it's as long as it says, and nothing falls over)
    Src t = {malloc((size_t)s.n), k % 3 ? s.n : rand() % s.n, 0, 0};
    memcpy(t.b, s.b, (size_t)s.n);
    for (int i = 0; i < 1 << (k % 12); i++) t.b[rand() % s.n] = (uint8_t)rand();
    if ((r = lv_remux_open(src_read, &t, t.n, &stop, &why))) {
      int64_t p = 0;
      for (int n; (n = lv_remux_read(r, p, b, 20000)) > 0;) p += n;
      CHECK(p == lv_remux_size(r), "a broken one: %d of %d bytes", (int)p, (int)lv_remux_size(r));
      lv_remux_close(r);
    }
    free(t.b);
  }
  free(a); free(b); free(s.b);
  if (bad) return 1;
  printf("remux: ok\n");
  return 0;
}
