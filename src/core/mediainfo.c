// Video lengths from file headers (mediainfo.h): the boxes of an MP4, the elements of a WebM.
#include "mediainfo.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

// --- MP4: moov > mvhd (timescale, duration) ---
static double mvhd_secs(const unsigned char *p, size_t n) {
  if (n < 4) return 0;
  if (p[0] == 1) {
    if (n < 4 + 8 + 8 + 4 + 8) return 0;
    uint32_t ts = be32(p + 20);
    uint64_t d = be64(p + 24);
    return ts && d != UINT64_MAX ? (double)d / ts : 0;
  }
  if (n < 4 + 4 + 4 + 4 + 4) return 0;
  uint32_t ts = be32(p + 12), d = be32(p + 16);
  return ts && d != UINT32_MAX ? (double)d / ts : 0;
}
static double moov_secs(const unsigned char *p, size_t n) {
  size_t at = 0;
  while (at + 8 <= n) {
    uint64_t sz = be32(p + at);
    size_t hd = 8;
    if (sz == 1) { if (at + 16 > n) break; sz = be64(p + at + 8); hd = 16; }
    else if (sz == 0) sz = n - at;
    if (sz < hd || sz > n - at) break;
    if (!memcmp(p + at + 4, "mvhd", 4)) return mvhd_secs(p + at + hd, (size_t)sz - hd);
    at += (size_t)sz;
  }
  return 0;
}

// --- WebM/Matroska: Segment > Info > TimecodeScale, Duration ---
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
static double webm_secs(const unsigned char *p, size_t n) {
  size_t at = 0;
  int in_segment = 0;
  while (at < n) {
    uint32_t id; uint64_t sz;
    int a = ebml_id(p + at, n - at, &id);
    if (!a) return 0;
    int b = ebml_size(p + at + a, n - at - a, &sz);
    if (!b) return 0;
    size_t body = at + a + b;
    if (body > n) return 0;
    if (id == 0x18538067) { in_segment = 1; at = body; continue; } // (Segment: its children)
    if (in_segment && id == 0x1549A966) { // (Info)
      size_t end = sz == UINT64_MAX || sz > n - body ? n : body + (size_t)sz;
      double scale = 1000000, dur = 0;
      for (size_t q = body; q < end;) {
        uint32_t cid; uint64_t csz;
        int ca = ebml_id(p + q, end - q, &cid);
        if (!ca) break;
        int cb = ebml_size(p + q + ca, end - q - ca, &csz);
        if (!cb || csz == UINT64_MAX || csz > end - q - ca - cb) break;
        const unsigned char *v = p + q + ca + cb;
        if (cid == 0x2AD7B1 && csz >= 1 && csz <= 8) { uint64_t s = 0; for (uint64_t i = 0; i < csz; i++) s = s << 8 | v[i]; scale = (double)s; }
        else if (cid == 0x4489) dur = read_float(v, csz);
        q += ca + cb + (size_t)csz;
      }
      double secs = dur * scale / 1e9;
      return secs > 0 && secs < 1e7 ? secs : 0;
    }
    if (sz == UINT64_MAX || sz > n - body) return 0; // (a child we can't step over)
    at = body + (size_t)sz;
  }
  return 0;
}

double lv_media_duration_mem(const unsigned char *b, size_t n) {
  if (n >= 4 && be32(b) == 0x1A45DFA3) return webm_secs(b, n);
  // (MP4: the top boxes; moov found here only if it's in these bytes)
  size_t at = 0;
  while (at + 8 <= n) {
    uint64_t sz = be32(b + at);
    size_t hd = 8;
    if (sz == 1) { if (at + 16 > n) break; sz = be64(b + at + 8); hd = 16; }
    else if (sz == 0) sz = n - at;
    if (sz < hd) break;
    if (!memcmp(b + at + 4, "moov", 4)) return sz <= n - at ? moov_secs(b + at + hd, (size_t)sz - hd) : 0;
    if (sz > n - at) break;
    at += (size_t)sz;
  }
  return 0;
}

double lv_media_duration(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  setvbuf(f, NULL, _IONBF, 0); // (a few small reads, then a big one: straight from the card, not 1 KB at a time)
  static const size_t HEAD = 256 * 1024;
  unsigned char buf[16];
  double secs = 0;
  if (fread(buf, 1, 8, f) == 8) {
    if (be32(buf) == 0x1A45DFA3) { // (WebM: the Info is near the start)
      unsigned char *b = malloc(HEAD);
      if (b) { rewind(f); size_t n = fread(b, 1, HEAD, f); secs = webm_secs(b, n); free(b); }
    } else {
      // MP4: step over the top boxes (mdat can be most of the file) to moov, then read it whole
      long long at = 0;
      for (int guard = 0; guard < 64; guard++) {
        if (fseeko(f, at, SEEK_SET) != 0 || fread(buf, 1, 16, f) < 8) break;
        uint64_t sz = be32(buf);
        size_t hd = 8;
        if (sz == 1) { sz = be64(buf + 8); hd = 16; }
        if (sz < hd && sz != 0) break;
        if (!memcmp(buf + 4, "moov", 4)) {
          if (sz == 0 || sz > 64 * 1024 * 1024) break;
          unsigned char *m = malloc((size_t)sz - hd);
          if (m && fseeko(f, at + (long long)hd, SEEK_SET) == 0 && fread(m, 1, (size_t)sz - hd, f) == (size_t)sz - hd) secs = moov_secs(m, (size_t)sz - hd);
          free(m);
          break;
        }
        if (sz == 0) break;
        at += (long long)sz;
      }
    }
  }
  fclose(f);
  return secs;
}
