// A video its site sends in pieces (src/media/hls.c): its lists read, each piece's place, the key, pictures and sound put
// into one; lists and pieces cut short and scrambled. hls_test: what needs no video; hls_test DIR: with those of
// tests/player_media.sh (hls_*.ts) too, and what comes of them into
// DIR/hls_out.ts, and DIR/pieces.ts for player_test.c.
#include "../src/media/hls.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("hls: line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define U "https://v.example/stream/copper-sky-1/"

static const char SIZES[] = "#EXTM3U\n#EXT-X-VERSION:3\n"
  "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"English\",LANGUAGE=\"en\",DEFAULT=YES,URI=\"/e/en.m3u8\"\n"
  "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"Japanese\",LANGUAGE=\"ja\",DEFAULT=NO,URI=\"ja.m3u8?a=1,2\"\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=8600000,RESOLUTION=1920x1080,CODECS=\"avc1.640028,mp4a.40.2\",AUDIO=\"a\"\n1080.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=900000,RESOLUTION=1280x720,CODECS=\"av01.0.05M.08\",AUDIO=\"a\"\n720av1.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=1600000,RESOLUTION=1280x720,CODECS=\"avc1.64001f,mp4a.40.2\",AUDIO=\"a\"\r\n720.m3u8\r\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=940000,RESOLUTION=854x480,CODECS=\"avc1.64001e,mp4a.40.2\",AUDIO=\"a\"\n480.m3u8\n";
static void lists(void) {
  char p[600], s[600];
  int rate = 0;
  CHECK(lv_hls_is("https://a/b/master.m3u8") && lv_hls_is("https://a/b.m3u8?x=1") && !lv_hls_is("https://a/b.mp4") && !lv_hls_is("https://a/b.mp4?u=x.m3u8"), "by its address");
  CHECK(lv_hls_pick(SIZES, U "master.m3u8", 720, p, s, sizeof p, &rate) == 1 && !strcmp(p, U "720.m3u8") && !strcmp(s, U "ja.m3u8?a=1,2") && rate == 1600000, "%s, %s, %d", p, s, rate);
  CHECK(lv_hls_pick(SIZES, U "master.m3u8", 480, p, s, sizeof p, &rate) == 1 && !strcmp(p, U "480.m3u8"), "%s", p);
  CHECK(lv_hls_pick(SIZES, U "master.m3u8", 240, p, s, sizeof p, &rate) == 1 && !strcmp(p, U "480.m3u8"), "none that small: %s", p);
  CHECK(lv_hls_pick("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=5\nhttps://b.example/x.m3u8\n", U "m.m3u8", 720, p, s, sizeof p, &rate) == 1 && !strcmp(p, "https://b.example/x.m3u8") && !s[0], "one that says nothing: %s", p);
  CHECK(lv_hls_pick("#EXTM3U\n#EXTINF:4,\na.ts\n#EXT-X-ENDLIST\n", U "m.m3u8", 720, p, s, sizeof p, &rate) == 0, "pieces already");
  CHECK(lv_hls_pick("<html>", U "m.m3u8", 720, p, s, sizeof p, &rate) == -1 && lv_hls_pick("", U, 720, p, s, sizeof p, &rate) == -1, "no list");
}
static const char PICS[] = "#EXTM3U\n#EXT-X-TARGETDURATION:4\n#EXT-X-MEDIA-SEQUENCE:3\n#EXT-X-KEY:METHOD=AES-128,URI=\"/k/one\"\n#EXTINF:4.0,\np0.jpg\n#EXTINF:4.0,\np1.jpg\n"
  "#EXT-X-KEY:METHOD=AES-128,URI=\"/k/two\",IV=0x000102030405060708090a0b0c0d0e0f\n#EXTINF:2.5,\np2.jpg\n#EXT-X-KEY:METHOD=NONE\n#EXTINF:1.0,\nhttps://c.example/p3.ts\n#EXT-X-ENDLIST\n";
static const char SND[] = "#EXTM3U\n#EXTINF:3.0,\ns0.aac\n#EXTINF:3.0,\ns1.aac\n#EXTINF:3.0,\ns2.aac\n#EXTINF:2.5,\ns3.aac\n#EXT-X-ENDLIST\n";
static void places(void) {
  const char *why = NULL;
  LvHls *h = lv_hls_new(PICS, U "720.m3u8", SND, "https://s.example/a/ja.m3u8", 1600000, &why), *g = lv_hls_new(PICS, U "720.m3u8?again=1", SND, "https://s.example/b/ja.m3u8", 1600000, &why);
  char u[600];
  int f;
  CHECK(h && g && lv_hls_places(h) == 4 && lv_hls_ms(h) == 11500 && lv_hls_same(h, g), "%s", why ? why : "?");
  if (!h || !g) return;
  for (int k = 0; k < 4; k++) {
    const int64_t a = lv_hls_from(h, k), b = lv_hls_from(h, k + 1);
    CHECK(!(a % 188) && b - a >= 512 * 1024 && lv_hls_of(h, a) == k && lv_hls_of(h, b - 1) == k, "place %d: %lld to %lld", k, (long long)a, (long long)b);
    CHECK(lv_hls_when(h, lv_hls_at(h, k)) == k && lv_hls_when(h, lv_hls_at(h, k) + 900) == k, "when place %d is", k);
  }
  CHECK(lv_hls_at(h, 2) == 8000 && lv_hls_when(h, 99999) == 3 && lv_hls_when(h, -5) == 0 && lv_hls_of(h, 1ll << 50) == 3 && lv_hls_of(h, -1) == 0, "past its ends");
  CHECK(lv_hls_url(h, 0, 0, u, sizeof u) && !strcmp(u, U "p0.jpg") && lv_hls_url(h, 0, 3, u, sizeof u) && !strcmp(u, "https://c.example/p3.ts") && lv_hls_url(h, 1, 1, u, sizeof u) && !strcmp(u, "https://s.example/a/s1.aac"), "%s", u);
  CHECK(!lv_hls_url(h, 0, 4, u, sizeof u) && !lv_hls_url(h, 0, 0, u, 10), "no such piece, or no room for its address");
  CHECK(!strcmp(lv_hls_locked(h, 0, 0), "https://v.example/k/one") && lv_hls_locked(h, 0, 0) == lv_hls_locked(h, 0, 1) && !strcmp(lv_hls_locked(h, 0, 2), "https://v.example/k/two") && !lv_hls_locked(h, 0, 3) && !lv_hls_locked(h, 1, 0), "their keys");
  // (the sound of each place: every piece that's heard while it's shown)
  const int want[4][2] = {{0, 2}, {1, 2}, {2, 2}, {3, 1}};
  for (int k = 0; k < 4; k++) { const int n = lv_hls_sounds(h, k, &f); CHECK(n >= 1 && f <= want[k][0] && f + n >= want[k][0] + want[k][1], "place %d's sound: %d from %d", k, n, f); }
  // (locked as the list says: by the piece's number, or by what it gives)
  static const uint8_t key[16] = "0123456789abcdef";
  for (int i = 0; i < 3; i++) {
    uint8_t iv[16] = {0}, in[188 * 3], out[188 * 3 + 32];
    int a = 0, b = 0;
    if (i == 2) for (int k = 0; k < 16; k++) iv[k] = (uint8_t)k; else iv[15] = (uint8_t)(3 + i);
    for (size_t k = 0; k < sizeof in; k++) in[k] = k % 188 ? (uint8_t)(k * 7) : 0x47;
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(c, EVP_aes_128_cbc(), NULL, key, iv);
    EVP_EncryptUpdate(c, out, &a, in, sizeof in);
    EVP_EncryptFinal_ex(c, out + a, &b);
    EVP_CIPHER_CTX_free(c);
    size_t n = (size_t)(a + b);
    CHECK(lv_hls_open(h, 0, i, key, out, &n) == 0 && n == sizeof in && !memcmp(out, in, n), "piece %d opened: %d bytes", i, (int)n);
    n = 160;
    CHECK(lv_hls_open(h, 0, i, (const uint8_t *)"another key.....", out, &n) != 0 || n <= 160, "another key");
  }
  lv_hls_free(h); lv_hls_free(g);
  // (what can't be played is said to be so)
  static const char *const NO[] = {"", "<html>", "#EXTM3U\n#EXT-X-ENDLIST\n", "#EXTM3U\n#EXTINF:4,\na.ts\n", "#EXTM3U\n#EXT-X-MAP:URI=\"i.mp4\"\n#EXTINF:4,\na.m4s\n#EXT-X-ENDLIST\n",
    "#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"x\"\n#EXTINF:4,\na.ts\n#EXT-X-ENDLIST\n"};
  for (int k = 0; k < 6; k++) { why = NULL; h = lv_hls_new(NO[k], U "x.m3u8", NULL, NULL, 0, &why); CHECK(!h && why && why[0], "list %d was taken", k); lv_hls_free(h); }
  uint8_t e[1000];
  for (int64_t at = 0; at < 400; at += 37) {
    lv_hls_empty(e, 188 * 1000 + at, 1000);
    int ok = 1;
    for (int k = 0; k < 1000; k++) { const int in = (int)((at + k) % 188); if ((in == 0 && e[k] != 0x47) || (in == 1 && (e[k] & 31) != 31) || (in == 2 && e[k] != 255)) ok = 0; }
    CHECK(ok, "the empty packets from %d on", (int)at);
  }
}
static uint8_t *slurp(const char *d, const char *f, size_t *n) {
  char p[600];
  snprintf(p, sizeof p, "%s/%s", d, f);
  FILE *o = fopen(p, "rb");
  if (!o) return NULL;
  fseek(o, 0, SEEK_END); *n = (size_t)ftell(o); fseek(o, 0, SEEK_SET);
  uint8_t *b = malloc(*n + 1);
  if (fread(b, 1, *n, o) != *n) *n = 0;
  fclose(o);
  return b;
}
static unsigned rs = 777;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
// (whole packets, each stream's numbers in order, its table at the start of each place: what a player needs to begin at any)
static void ts_right(const uint8_t *b, size_t n, int k) {
  int last[8192], pics = 0, snd = 0;
  for (int i = 0; i < 8192; i++) last[i] = -1;
  CHECK(!(n % 188) && n >= 188 * 3 && b[0] == 0x47 && !(b[1] & 31) && !b[2], "place %d: %d bytes", k, (int)n);
  for (size_t p = 0; p + 188 <= n; p += 188) {
    const int pid = (b[p + 1] & 31) << 8 | b[p + 2], c = b[p + 3] & 15, load = b[p + 3] >> 4 & 1;
    if (b[p] != 0x47) { CHECK(0, "place %d: no packet at %d", k, (int)p); return; }
    if (load) { if (last[pid] >= 0 && c != ((last[pid] + 1) & 15)) { CHECK(0, "place %d: %d's packets skip at %d", k, pid, (int)p); return; } last[pid] = c; }
    pics += pid == 0x100; snd += pid == 0x101;
  }
  CHECK(pics && snd, "place %d: %d of its pictures, %d of its sound", k, pics, snd);
}
static void made(const char *d) {
  size_t ln, sn, n[8], m[8];
  char *lp = (char *)slurp(d, "hls_p.m3u8", &ln), *ls = (char *)slurp(d, "hls_s.m3u8", &sn), f[64], u[600];
  const char *why = NULL;
  CHECK(lp && ls, "no lists in %s", d);
  if (!lp || !ls) return;
  lp[ln] = ls[sn] = 0;
  LvHls *h = lv_hls_new(lp, "https://v/hls_p.m3u8", ls, "https://v/hls_s.m3u8", 400000, &why);
  snprintf(f, sizeof f, "%s", "hls_out.ts");
  snprintf(u, sizeof u, "%s/%s", d, f);
  FILE *o = fopen(u, "wb");
  snprintf(u, sizeof u, "%s/pieces.ts", d); // (and as the player reads it: each in its place, and the empty packets after it)
  FILE *all = fopen(u, "wb");
  static uint8_t none[188 * 100];
  CHECK(h && lv_hls_places(h) >= 3 && lv_hls_places(h) <= 8, "%s", why ? why : "its places");
  if (!h) return;
  uint8_t *p[8] = {0}, *s[8] = {0};
  for (int k = 0; k < lv_hls_places(h); k++) { lv_hls_url(h, 0, k, u, sizeof u); p[k] = slurp(d, strrchr(u, '/') + 1, &n[k]); CHECK(p[k] != NULL, "%s", u); }
  for (int k = 0; k < 8 && lv_hls_url(h, 1, k, u, sizeof u); k++) { s[k] = slurp(d, strrchr(u, '/') + 1, &m[k]); CHECK(s[k] != NULL, "%s", u); }
  for (int k = 0; k < lv_hls_places(h); k++) {
    int first;
    const int c = lv_hls_sounds(h, k, &first);
    uint8_t *b = NULL;
    size_t bn = 0;
    const int r = lv_hls_make(h, k, p[k], n[k], (const uint8_t *const *)s + first, m + first, &b, &bn);
    CHECK(!r && b && (int64_t)bn <= lv_hls_from(h, k + 1) - lv_hls_from(h, k), "place %d: %d, %d bytes", k, r, (int)bn);
    if (r) continue;
    ts_right(b, bn, k);
    fwrite(b, 1, bn, o); fwrite(b, 1, bn, all);
    for (int64_t at = lv_hls_from(h, k) + (int64_t)bn, to = lv_hls_from(h, k + 1); at < to; at += (int64_t)sizeof none) {
      const int c = to - at < (int64_t)sizeof none ? (int)(to - at) : (int)sizeof none;
      lv_hls_empty(none, at, c);
      fwrite(none, 1, (size_t)c, all);
    }
    free(b);
    // (cut short, and with bytes gone wrong: made or not, nothing falls over)
    for (int i = 0; i < 60; i++) {
      size_t pn = i % 3 ? n[k] : rnd() % (n[k] + 1);
      uint8_t *pp = malloc(pn + 1), *ss[8];
      size_t mm[8];
      memcpy(pp, p[k], pn);
      for (int x = 0; x < c; x++) { mm[x] = i % 4 == 1 ? rnd() % (m[first + x] + 1) : m[first + x]; ss[x] = malloc(mm[x] + 1); memcpy(ss[x], s[first + x], mm[x]); }
      for (unsigned x = 0; pn && x < 1u << (i % 9); x++) pp[rnd() % pn] = (uint8_t)rnd();
      for (unsigned x = 0; c && mm[0] && x < (unsigned)(i % 40); x++) ss[0][rnd() % mm[0]] = (uint8_t)rnd();
      b = NULL;
      if (!lv_hls_make(h, k, pp, pn, (const uint8_t *const *)ss, mm, &b, &bn)) { CHECK((int64_t)bn <= lv_hls_from(h, k + 1) - lv_hls_from(h, k) && !(bn % 188), "a broken one is longer than its place"); free(b); }
      free(pp);
      for (int x = 0; x < c; x++) free(ss[x]);
    }
  }
  fclose(o); fclose(all);
  for (int k = 0; k < 8; k++) { free(p[k]); free(s[k]); }
  free(lp); free(ls);
  lv_hls_free(h);
}
static void broken(void) {
  static const char *const T[] = {SIZES, PICS, SND};
  char p[600], s[600], u[600];
  int rate, f;
  for (int i = 0; i < 6000; i++) {
    const char *from = T[i % 3];
    size_t n = strlen(from);
    if (i & 8) n = rnd() % (n + 1);
    char *t = malloc(n + 1);
    memcpy(t, from, n); t[n] = 0;
    for (unsigned k = 0; n && k < 1u << (i % 6); k++) t[rnd() % n] = (char)(rnd() % 3 ? "\n#,=\":0129E-./"[rnd() % 14] : (int)(1 + rnd() % 255));
    lv_hls_pick(t, U "m.m3u8", 720, p, s, i & 1 ? sizeof p : 20, &rate);
    LvHls *h = lv_hls_new(t, U "m.m3u8", i & 2 ? SND : i & 4 ? t : NULL, U "s.m3u8", (int)rnd(), NULL);
    for (int k = -1; h && k <= lv_hls_places(h) && k < 40; k++) { lv_hls_url(h, 0, k, u, sizeof u); lv_hls_url(h, 1, k, u, sizeof u); lv_hls_locked(h, 0, k); if (k >= 0 && k < lv_hls_places(h)) { lv_hls_sounds(h, k, &f); lv_hls_from(h, k); } }
    lv_hls_free(h);
    free(t);
  }
}
int main(int argc, char **argv) {
  lists();
  places();
  broken();
  if (argc > 1) made(argv[1]);
  if (bad) return 1;
  printf("hls: ok%s\n", argc > 1 ? "" : " (without a video)");
  return 0;
}
