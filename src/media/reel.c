// The previews kept on the card (reel.h).
#include "reel.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { PIECE = 128 << 10 }; // (written at a time)
struct LvReelOut {
  FILE *f;
  char path[512];
  int bad, enc, cw, ch, n;
  uint8_t key[32], nonce[12];
  uint64_t at;              // (what's written, without the head an encrypted one has)
  size_t held;
  uint32_t from[LV_REEL_PARTS + 1];
  uint8_t b[PIECE];
};
typedef struct { char is[4]; uint16_t cw, ch, n, whole; uint32_t ms, parts; } Index; // (then the times, then where each part begins and the last ends, then each one's look, then the video's own size, if it's known)
typedef struct { uint32_t at, size; char is[4]; } Tail;
static const char OURS[4] = {'L', 'V', 'R', '2'};

static void flush(LvReelOut *o) {
  if (!o->held || o->bad) { o->held = 0; return; }
  if (o->enc) lv_chacha20_xor(o->key, o->nonce, o->at, o->b, o->held);
  if (fwrite(o->b, 1, o->held, o->f) != o->held) o->bad = 1;
  o->at += o->held;
  o->held = 0;
  if (lv_file_rest) lv_file_rest(PIECE);
}
static void put(LvReelOut *o, const void *p, size_t n) {
  while (n) {
    const size_t t = n < PIECE - o->held ? n : PIECE - o->held;
    memcpy(o->b + o->held, p, t);
    o->held += t; p = (const uint8_t *)p + t; n -= t;
    if (o->held == PIECE) flush(o);
  }
}
static void part_name(const LvReelOut *o, char *to, size_t cap) { snprintf(to, cap, "%s.part", o->path); }
LvReelOut *lv_reel_new(const char *path, const uint8_t *key, int cw, int ch) {
  if (cw < 8 || ch < 8 || cw > LV_LEAF || ch > LV_LEAF || strlen(path) >= sizeof ((LvReelOut *)0)->path) return NULL;
  LvReelOut *o = malloc(sizeof *o);
  char tmp[520];
  if (!o) return NULL;
  memset(o, 0, offsetof(LvReelOut, b));
  strcpy(o->path, path);
  part_name(o, tmp, sizeof tmp);
  if (!(o->f = lv_fopen_big(tmp, "wb"))) { free(o); return NULL; }
  o->cw = cw; o->ch = ch;
  if (key) {
    uint8_t head[16] = {'L', 'V', 'X', '1'};
    o->enc = 1;
    memcpy(o->key, key, 32);
    lv_random(o->nonce, 12);
    memcpy(head + 4, o->nonce, 12);
    if (fwrite(head, 1, 16, o->f) != 16) o->bad = 1;
  }
  return o;
}
void lv_reel_add(LvReelOut *o, const uint8_t *blocks, const uint8_t *changed) {
  const int per = lv_reel_per(o->cw, o->ch), all = o->cw * o->ch / 16, k = o->n % per;
  if (o->n >= LV_REEL_MOST || o->n / per >= LV_REEL_PARTS) return;
  if (!k) { o->from[o->n / per] = (uint32_t)(o->at + o->held); put(o, blocks, (size_t)all * 8); o->n++; return; }
  put(o, changed, (size_t)(all + 7) / 8);
  for (int b = 0; b < all;) {
    if (!(b & 7) && !changed[b >> 3]) { b += 8; continue; }
    if (!(changed[b >> 3] >> (b & 7) & 1)) { b++; continue; }
    const int first = b;
    while (b < all && changed[b >> 3] >> (b & 7) & 1) b++;
    put(o, blocks + first * 8, (size_t)(b - first) * 8);
  }
  o->n++;
}
int lv_reel_end(LvReelOut *o, const LvReel *r) {
  char tmp[520];
  part_name(o, tmp, sizeof tmp);
  int ok = r && r->n == o->n && o->n > 0;
  if (ok) {
    const int per = lv_reel_per(o->cw, o->ch), parts = (o->n + per - 1) / per;
    const Index x = {{OURS[0], OURS[1], OURS[2], OURS[3]}, (uint16_t)o->cw, (uint16_t)o->ch, (uint16_t)o->n, (uint16_t)r->whole, (uint32_t)r->ms, (uint32_t)parts};
    Tail t = {(uint32_t)(o->at + o->held), 0, {OURS[0], OURS[1], OURS[2], OURS[3]}};
    o->from[parts] = t.at;
    put(o, &x, sizeof x); put(o, r->at, (size_t)o->n * 2); put(o, o->from, (size_t)(parts + 1) * 4); put(o, r->look, (size_t)o->n * LV_REEL_LOOK);
    if (r->vw > 0 && r->vh > 0 && r->vw < 65536 && r->vh < 65536) { const uint16_t own[2] = {(uint16_t)r->vw, (uint16_t)r->vh}; put(o, own, sizeof own); }
    t.size = (uint32_t)(o->at + o->held) - t.at;
    put(o, &t, sizeof t);
    flush(o);
  }
  ok = fclose(o->f) == 0 && ok && !o->bad;
  if (ok) { remove(o->path); ok = rename(tmp, o->path) == 0; } // (the Vita's rename won't replace a file)
  if (!ok) remove(tmp);
  memset(o->key, 0, sizeof o->key);
  free(o);
  return ok ? 0 : -1;
}

int lv_reel_open(LvReelIn *i, const char *path, const uint8_t *key) {
  uint8_t b[LV_REEL_MOST * (LV_REEL_LOOK + 2) + LV_REEL_PARTS * 4 + 128];
  Index x;
  Tail t;
  memset(i, 0, sizeof *i);
  if (lv_open_direct(&i->f, path, key) != 0) return -1;
  const uint64_t len = i->f.len;
  const size_t n = len < sizeof b ? (size_t)len : sizeof b;
  if (n < sizeof t + sizeof x || lv_read_at(&i->f, len - n, b, n) != n) goto no;
  memcpy(&t, b + n - sizeof t, sizeof t);
  if (memcmp(t.is, OURS, 4) || t.size > n - sizeof t || t.size < sizeof x || (uint64_t)t.at + t.size + sizeof t != len) goto no;
  const uint8_t *p = b + n - sizeof t - t.size;
  memcpy(&x, p, sizeof x);
  if (memcmp(x.is, OURS, 4) || x.cw < 8 || x.ch < 8 || x.cw > LV_LEAF || x.ch > LV_LEAF || (x.cw | x.ch) & 3 || x.n < 2 || x.n > LV_REEL_MOST || x.ms < 1 || x.ms > 60000) goto no;
  const int per = lv_reel_per(x.cw, x.ch), parts = (x.n + per - 1) / per, all = x.cw * x.ch / 16;
  const size_t all_of_it = sizeof x + (size_t)x.n * (2 + LV_REEL_LOOK) + (size_t)(parts + 1) * 4;
  uint16_t own[2] = {0, 0};
  if ((int)x.parts != parts || parts > LV_REEL_PARTS || (t.size != all_of_it && t.size != all_of_it + sizeof own)) goto no;
  if (t.size > all_of_it) memcpy(own, p + all_of_it, sizeof own);
  i->r.vw = own[0]; i->r.vh = own[1];
  i->r.cw = x.cw; i->r.ch = x.ch; i->r.n = x.n; i->r.ms = (int)x.ms; i->r.whole = x.whole != 0;
  memcpy(i->r.at, p + sizeof x, (size_t)x.n * 2);
  i->r.at[x.n] = (uint16_t)x.ms;
  memcpy(i->from, p + sizeof x + (size_t)x.n * 2, (size_t)(parts + 1) * 4);
  memcpy(i->r.look, p + sizeof x + (size_t)x.n * 2 + (size_t)(parts + 1) * 4, (size_t)x.n * LV_REEL_LOOK);
  i->parts = parts;
  for (int k = 0; k < x.n; k++) if (i->r.at[k] >= i->r.at[k + 1]) goto no;
  for (int k = 0; k < parts; k++) {
    const uint32_t most = (uint32_t)(per * (all * 8 + (all + 7) / 8));
    if (i->from[k + 1] > t.at || i->from[k] >= i->from[k + 1] || i->from[k + 1] - i->from[k] > most || i->from[k + 1] - i->from[k] < (uint32_t)all * 8) goto no;
  }
  if (i->r.at[0]) goto no;
  return 0;
no:
  lv_reel_close(i);
  return -1;
}
uint8_t *lv_reel_part(LvReelIn *i, int part, size_t *n) {
  if (part < 0 || part >= i->parts) return NULL;
  const size_t size = i->from[part + 1] - i->from[part];
  uint8_t *b = malloc(size);
  if (b && lv_read_at(&i->f, i->from[part], b, size) != size) { free(b); return NULL; }
  *n = size;
  return b;
}
int lv_reel_next(const uint8_t **at, const uint8_t *end, int first, uint8_t *blocks, int cw, int ch) {
  const int all = cw * ch / 16;
  const uint8_t *p = *at;
  if (first) {
    if (end - p < all * 8) return 0;
    memcpy(blocks, p, (size_t)all * 8);
    *at = p + all * 8;
    return 1;
  }
  if (end - p < (all + 7) / 8) return 0;
  const uint8_t *bits = p;
  p += (all + 7) / 8;
  for (int b = 0; b < all;) {
    const unsigned m = bits[b >> 3] >> (b & 7);
    if (!m) { b = (b | 7) + 1; continue; }
    if (!(m & 1)) { b++; continue; }
    const int from = b;
    while (b < all && bits[b >> 3] >> (b & 7) & 1) b++;
    if (end - p < (b - from) * 8) return 0;
    memcpy(blocks + from * 8, p, (size_t)(b - from) * 8);
    p += (b - from) * 8;
  }
  *at = p;
  return 1;
}
void lv_reel_close(LvReelIn *i) { lv_close(&i->f); memset(&i->f, 0, sizeof i->f); }
