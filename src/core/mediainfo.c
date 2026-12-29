// Video lengths and sizes from file headers (mediainfo.h): the boxes of an MP4, the elements of a WebM.
#include "mediainfo.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

// (a few bytes at a time, from wherever they are: the file isn't read whole, and nothing of it is kept)
typedef struct { LvMediaRead read; void *u; int64_t size; } Src;
static size_t get(const Src *s, int64_t at, void *b, size_t n) {
  if (at < 0 || at >= s->size) return 0;
  if ((int64_t)n > s->size - at) n = (size_t)(s->size - at);
  const long k = s->read(s->u, at, b, n);
  return k > 0 ? (size_t)k : 0;
}

// --- MP4: moov > mvhd (timescale, duration); moov > trak > tkhd (size, and how it's turned), mdia > hdlr ---
typedef struct { char is[4]; int64_t body, end; } Box;
static int box_at(const Src *s, int64_t at, int64_t end, Box *x) {
  unsigned char h[16];
  if (at + 8 > end) return 0;
  const size_t n = get(s, at, h, 16);
  if (n < 8) return 0;
  uint64_t sz = be32(h);
  int hd = 8;
  if (sz == 1) { if (n < 16) return 0; sz = be64(h + 8); hd = 16; }
  else if (sz == 0) sz = (uint64_t)(end - at);
  if (sz < (uint64_t)hd || sz > (uint64_t)INT64_MAX / 2) return 0;
  memcpy(x->is, h + 4, 4);
  x->body = at + hd;
  x->end = at + (int64_t)sz;
  return 1;
}
static void mvhd(const Src *s, const Box *x, LvMedia *m) {
  unsigned char b[32];
  const size_t n = get(s, x->body, b, sizeof b);
  if (n < 20 || x->end - x->body < (b[0] == 1 ? 32 : 20)) return;
  const uint32_t ts = b[0] == 1 ? n < 32 ? 0 : be32(b + 20) : be32(b + 12);
  const uint64_t d = b[0] == 1 ? be64(b + 24) : be32(b + 16);
  if (ts && d != (b[0] == 1 ? UINT64_MAX : UINT32_MAX)) m->secs = (double)d / ts;
}
int lv_lang_dub(const char *l) {
  static const char DUB[] = "rus spa por fra fre deu ger ita pol tur ara hin tam tel tha vie kor zho chi ind may msa ukr ces cze hun ron rum ell gre nld dut swe ces fil tgl ";
  if (!l || strlen(l) != 3) return 0;
  for (const char *p = DUB; *p; p += 4) if (!strncasecmp(p, l, 3)) return 1;
  return 0;
}
static void lang_is(LvMedia *m, const char *l) { if (l[0] && (!m->lang[0] || (lv_lang_japanese(l) && !lv_lang_japanese(m->lang)))) snprintf(m->lang, sizeof m->lang, "%.3s", l); }
static void trak(const Src *s, const Box *t, LvMedia *m) {
  int w = 0, h = 0, video = 0;
  char lang[4] = "";
  Box x;
  for (int64_t at = t->body, k = 0; k < 16 && box_at(s, at, t->end, &x); at = x.end, k++) {
    if (!memcmp(x.is, "tkhd", 4)) {
      unsigned char b[96];
      const size_t n = get(s, x.body, b, sizeof b), o = n && b[0] == 1 ? 12 : 0;
      if (n < 84 + o || x.end - x.body < (int64_t)(84 + o)) continue;
      const int turned = !be32(b + 40 + o) && be32(b + 44 + o); // (a quarter turn: a phone held upright)
      w = (int)(be32(b + 76 + o) >> 16); h = (int)(be32(b + 80 + o) >> 16);
      if (turned) { const int was = w; w = h; h = was; }
    } else if (!memcmp(x.is, "mdia", 4)) {
      Box y;
      for (int64_t q = x.body, j = 0; j < 8 && box_at(s, q, x.end, &y); q = y.end, j++) {
        unsigned char b[12];
        if (!memcmp(y.is, "mdhd", 4)) { // (its language: three letters of five bits)
          unsigned char d[36];
          const size_t n = get(s, y.body, d, sizeof d), o = n && d[0] == 1 ? 32 : 20;
          const unsigned v = n >= o + 2 ? d[o] << 8 | d[o + 1] : 0;
          for (int c = 0; c < 3; c++) { const int l = (v >> (10 - 5 * c) & 31) + 0x60; lang[c] = (char)(l >= 'a' && l <= 'z' ? l : 0); }
          if (!lang[0] || !lang[1] || !lang[2] || !strcmp(lang, "und")) lang[0] = 0;
        }
        if (!memcmp(y.is, "hdlr", 4)) { if (get(s, y.body, b, 12) == 12 && !memcmp(b + 8, "soun", 4)) lang_is(m, lang); video = get(s, y.body, b, 12) == 12 && !memcmp(b + 8, "vide", 4); break; }
      }
    }
  }
  if (video && w > 0 && h > 0 && !m->w) { m->w = w; m->h = h; }
}
static void mp4(const Src *s, LvMedia *m) {
  Box x, y;
  int64_t at = 0;
  for (int k = 0; k < 4096 && box_at(s, at, s->size, &x); at = x.end, k++) {
    if (memcmp(x.is, "moov", 4)) continue;
    if (x.end > s->size) x.end = s->size;
    for (int64_t q = x.body, j = 0; j < 64 && !(m->w && m->secs > 0 && lv_lang_japanese(m->lang)) && box_at(s, q, x.end, &y); q = y.end, j++) {
      if (!memcmp(y.is, "mvhd", 4)) mvhd(s, &y, m);
      else if (!memcmp(y.is, "trak", 4)) trak(s, &y, m);
    }
    return;
  }
}

// --- WebM/Matroska: Segment > Info > TimecodeScale, Duration; Tracks > TrackEntry > Video > its size ---
static int ebml_id(const unsigned char *p, size_t n, uint32_t *id) {
  if (!n || !p[0]) return 0;
  int len = 1;
  while (len <= 4 && !(p[0] & (0x80 >> (len - 1)))) len++;
  if (len > 4 || (size_t)len > n) return 0;
  uint32_t v = 0;
  for (int i = 0; i < len; i++) v = v << 8 | p[i];
  *id = v;
  return len;
}
static int ebml_size(const unsigned char *p, size_t n, uint64_t *sz) {
  if (!n || !p[0]) return 0;
  int len = 1;
  while (len <= 8 && !(p[0] & (0x80 >> (len - 1)))) len++;
  if (len > 8 || (size_t)len > n) return 0;
  uint64_t v = p[0] & (0xFF >> len);
  int ones = v == (uint64_t)(0xFF >> len);
  for (int i = 1; i < len; i++) { v = v << 8 | p[i]; if (p[i] != 0xFF) ones = 0; }
  *sz = ones ? UINT64_MAX : v; // (all ones: unknown, up to the end)
  return len;
}
static double read_float(const unsigned char *p, uint64_t n) {
  if (n == 4) { uint32_t u = be32(p); float f; memcpy(&f, &u, 4); return f; }
  if (n == 8) { uint64_t u = be64(p); double d; memcpy(&d, &u, 8); return d; }
  return 0;
}
static uint64_t read_uint(const unsigned char *p, uint64_t n) { uint64_t v = 0; for (uint64_t i = 0; i < n && i < 8; i++) v = v << 8 | p[i]; return v; }
// (one element of those from *at to `end`: its number, and what's in it, from *body on, n bytes)
static int element(const unsigned char *p, size_t *at, size_t end, uint32_t *id, size_t *body, size_t *n) {
  uint64_t sz;
  const int a = *at < end ? ebml_id(p + *at, end - *at, id) : 0, b = a ? ebml_size(p + *at + a, end - *at - a, &sz) : 0;
  if (!b || sz == UINT64_MAX || sz > end - *at - a - b) return 0;
  *body = *at + a + b; *n = (size_t)sz;
  *at = *body + *n;
  return 1;
}
static void webm(const Src *s, LvMedia *m) {
  static const size_t HEAD = 64 * 1024; // (an element's own bytes at most: neither is ever more than a few hundred)
  unsigned char h[16];
  int64_t at = 0, end = s->size;
  int in_segment = 0, got = 0;
  for (int k = 0; k < 256 && got != 3; k++) {
    uint32_t id; uint64_t sz;
    const size_t n = get(s, at, h, 16);
    const int a = ebml_id(h, n, &id), b = a ? ebml_size(h + a, n - a, &sz) : 0;
    if (!b) return;
    const int64_t body = at + a + b;
    if (!in_segment && id == 0x18538067) { in_segment = 1; at = body; continue; } // (Segment: its children)
    if (in_segment && id == 0x1F43B675) return; // (the pictures themselves: both come before them)
    if (sz == UINT64_MAX || sz > (uint64_t)(end - body)) return; // (one we can't step over)
    at = body + (int64_t)sz;
    if (!in_segment || (id != 0x1549A966 && id != 0x1654AE6B) || sz > HEAD || !sz) continue;
    unsigned char *p = malloc((size_t)sz);
    if (!p) return;
    const size_t have = get(s, body, p, (size_t)sz);
    size_t q = 0, c, cn;
    uint32_t cid;
    if (id == 0x1549A966) { // (Info)
      double scale = 1000000, dur = 0;
      while (element(p, &q, have, &cid, &c, &cn)) {
        if (cid == 0x2AD7B1 && cn >= 1 && cn <= 8) scale = (double)read_uint(p + c, cn);
        else if (cid == 0x4489) dur = read_float(p + c, cn);
      }
      const double secs = dur * scale / 1e9;
      if (secs > 0 && secs < 1e7) m->secs = secs;
      got |= 1;
    } else { // (Tracks > TrackEntry > Video > PixelWidth, PixelHeight, and what's cut off them)
      while (element(p, &q, have, &cid, &c, &cn)) {
        if (cid != 0xAE) continue;
        size_t e = c, ec, en;
        const size_t eend = c + cn;
        char lang[4] = "eng"; // (what it is when it isn't said)
        int sound = 0;
        while (element(p, &e, eend, &cid, &ec, &en)) {
          if (cid == 0x83 && en) sound = p[ec] == 2;
          else if ((cid == 0x22B59C || cid == 0x22B59D) && en && en < 9) snprintf(lang, sizeof lang, "%.*s", (int)(en < 3 ? en : 3), (const char *)p + ec);
        }
        if (sound && strcmp(lang, "und")) lang_is(m, lang);
        if (m->w) continue;
        e = c;
        while (element(p, &e, eend, &cid, &ec, &en)) {
          if (cid != 0xE0) continue;
          size_t v = ec, vc, vn;
          const size_t vend = ec + en;
          int64_t w = 0, hh = 0;
          while (element(p, &v, vend, &cid, &vc, &vn)) {
            const int64_t x = (int64_t)(read_uint(p + vc, vn) & 0xFFFFF);
            if (cid == 0xB0) w += x; else if (cid == 0xBA) hh += x;
            else if (cid == 0x54CC || cid == 0x54DD) w -= x; else if (cid == 0x54AA || cid == 0x54BB) hh -= x;
          }
          if (w > 0 && hh > 0) { m->w = (int)w; m->h = (int)hh; }
        }
      }
      got |= 2;
    }
    free(p);
  }
}

int lv_media_facts(LvMediaRead read, void *u, int64_t size, LvMedia *m) {
  const Src s = {read, u, size};
  unsigned char b[8];
  memset(m, 0, sizeof *m);
  if (get(&s, 0, b, 8) < 8) return 0;
  if (be32(b) == 0x1A45DFA3) webm(&s, m); else mp4(&s, m);
  if (!(m->secs > 0)) m->secs = 0; // (not a number: not one)
  if (m->w > 16384 || m->h > 16384) m->w = m->h = 0;
  return m->secs > 0 || m->w > 0;
}

typedef struct { LvMediaRead read; void *u; int64_t at; long n; unsigned char b[LV_MEDIA_PIECE]; } Far; // (the piece that came last: its boxes are read one after another)
static long far_read(void *u, int64_t at, void *b, size_t n) {
  Far *f = u;
  if (n > sizeof f->b) return f->read(f->u, at, b, n);
  if (f->n <= 0 || at < f->at || at + (int64_t)n > f->at + f->n) {
    const int end = f->n > 0 && f->n < (long)sizeof f->b && at >= f->at; // (that was the file's end: there's no more to come)
    if (!end) { f->n = f->read(f->u, at, f->b, sizeof f->b); f->at = at; }
  }
  if (f->n <= 0 || at >= f->at + f->n) return -1;
  const long left = (long)(f->at + f->n - at);
  if ((long)n > left) n = (size_t)left;
  memcpy(b, f->b + (at - f->at), n);
  return (long)n;
}
int lv_media_facts_far(LvMediaRead read, void *u, LvMedia *m) {
  memset(m, 0, sizeof *m);
  Far *f = malloc(sizeof *f);
  if (!f) return 0;
  f->read = read; f->u = u; f->at = 0; f->n = 0;
  const int ok = lv_media_facts(far_read, f, INT64_MAX / 4, m);
  free(f);
  return ok;
}

typedef struct { const unsigned char *b; size_t n; } Mem;
static long mem_read(void *u, int64_t at, void *b, size_t n) { const Mem *m = u; memcpy(b, m->b + at, n); return (long)n; }
int lv_media_facts_mem(const unsigned char *b, size_t n, LvMedia *m) { Mem u = {b, n}; return lv_media_facts(mem_read, &u, (int64_t)n, m); }
static long file_read(void *u, int64_t at, void *b, size_t n) { return fseeko(u, (off_t)at, SEEK_SET) == 0 ? (long)fread(b, 1, n, u) : -1; }
int lv_media_facts_file(const char *path, LvMedia *m) {
  memset(m, 0, sizeof *m);
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  setvbuf(f, NULL, _IONBF, 0); // (a few small reads: straight from the card, not 1 KB at a time)
  const int ok = fseeko(f, 0, SEEK_END) == 0 && lv_media_facts(file_read, f, (int64_t)ftello(f), m);
  fclose(f);
  return ok;
}
