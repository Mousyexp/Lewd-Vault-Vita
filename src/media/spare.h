// Which packets' pictures no other picture is decoded from: those can be left out, where there are more than there's time
// for, with nothing else spoiled. H.264's, HEVC's and AV1's (VP8 and VP9 hardly have any).
// Nothing of FFmpeg or of the Vita in here. Whatever isn't as expected: no, it's needed.
#pragma once
#include <stdint.h>
#include <string.h>

// ---- H.264 ----
// (a packet whose pictures no other picture is decoded from (each slice's nal_ref_idc 0: most B-frames):
//  one that can be left out with nothing else spoiled. nal: the length size, 0 start codes)
static inline int lv_avc_spare(const uint8_t *d, int n, int nal) {
  int vcl = 0;
  for (int at = 0; at < n;) {
    int len;
    if (nal) {
      if (at + nal > n) break;
      uint32_t l = 0;
      for (int k = 0; k < nal; k++) l = l << 8 | d[at + k];
      at += nal;
      if (l == 0 || l > (uint32_t)(n - at)) return 0; // (not as expected: kept)
      len = (int)l;
    } else {
      while (at + 3 <= n && !(d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 1)) at++;
      if (at + 3 > n) break;
      at += 3;
      int e = at;
      while (e + 3 <= n && !(d[e] == 0 && d[e + 1] == 0 && d[e + 2] == 1)) e++;
      len = (e + 3 <= n ? e : n) - at;
      if (len <= 0) continue;
    }
    int h = d[at], type = h & 0x1f, ref = (h >> 5) & 3;
    if (type == 5 || type == 7 || type == 8) return 0; // (a key frame, or the stream's settings)
    if (type >= 1 && type <= 4) { if (ref) return 0; vcl = 1; }
    at += len;
  }
  return vcl;
}

// ---- HEVC ----
typedef struct { int nal, top; } LvHevcSpare; // (how many bytes say how long a unit is, 0: start codes; the highest layer of them so far)
static inline void lv_hevc_spare_new(LvHevcSpare *s, const uint8_t *hvcc, int n) {
  s->top = 0;
  s->nal = n >= 23 && hvcc[0] == 1 ? (hvcc[21] & 3) + 1 : 0;
}
static inline int lv_hevc_spare(LvHevcSpare *s, const uint8_t *d, int n) {
  int spare = 0;
  for (int at = 0; at < n;) {
    int len;
    if (s->nal) {
      uint32_t l = 0;
      if (at + s->nal > n) break;
      for (int k = 0; k < s->nal; k++) l = l << 8 | d[at + k];
      at += s->nal;
      if (l < 2 || l > (uint32_t)(n - at)) return 0;
      len = (int)l;
    } else {
      while (at + 3 <= n && !(d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 1)) at++;
      at += 3;
      if (at + 2 > n) break;
      int e = at;
      while (e + 3 <= n && !(d[e] == 0 && d[e + 1] == 0 && d[e + 2] == 1)) e++;
      len = (e + 3 <= n ? e : n) - at;
    }
    const int type = d[at] >> 1 & 63, layer = (d[at + 1] & 7) - 1;
    if (type < 32) { // (a picture's. An even one below 16 isn't needed by others of its layer, but a higher one's may be made from it)
      if (layer > s->top) s->top = layer;
      if (type > 14 || type & 1 || layer < s->top) return 0;
      spare = 1;
    } else if (type <= 34) return 0; // (what all of them are read by)
    at += len;
  }
  return spare;
}

// ---- AV1 ----
typedef struct { int known, still, ids, idlen, order, tools, mv, model; } LvAv1Spare; // (what its sequence header says that a picture's own is read by)
typedef struct { const uint8_t *d; int n, at; } LvBits;
static inline unsigned lv_bits(LvBits *b, int n) {
  unsigned v = 0;
  for (; n > 0; n--, b->at++) v = v << 1 | (b->at >> 3 < b->n ? b->d[b->at >> 3] >> (7 - (b->at & 7)) & 1 : 0);
  return v;
}
static inline void lv_av1_uvlc(LvBits *b) { int z = 0; while (z < 32 && b->at < b->n * 8 && !lv_bits(b, 1)) z++; if (z < 32) lv_bits(b, z); }
static inline void lv_av1_seq(LvAv1Spare *s, const uint8_t *d, int n) {
  LvBits b = {d, n, 0};
  int delay = 0;
  memset(s, 0, sizeof *s);
  lv_bits(&b, 3); lv_bits(&b, 1);
  s->still = (int)lv_bits(&b, 1);
  if (s->still) lv_bits(&b, 5);
  else {
    if (lv_bits(&b, 1)) { // (its timing)
      lv_bits(&b, 32); lv_bits(&b, 32);
      if (lv_bits(&b, 1)) lv_av1_uvlc(&b);
      if ((s->model = (int)lv_bits(&b, 1))) { delay = (int)lv_bits(&b, 5) + 1; lv_bits(&b, 32); lv_bits(&b, 10); }
    }
    const int shown = (int)lv_bits(&b, 1), points = (int)lv_bits(&b, 5) + 1;
    for (int k = 0; k < points; k++) {
      lv_bits(&b, 12);
      if (lv_bits(&b, 5) > 7) lv_bits(&b, 1);
      if (s->model && lv_bits(&b, 1)) { lv_bits(&b, delay); lv_bits(&b, delay); lv_bits(&b, 1); }
      if (shown && lv_bits(&b, 1)) lv_bits(&b, 4);
    }
  }
  const int wb = (int)lv_bits(&b, 4) + 1, hb = (int)lv_bits(&b, 4) + 1;
  lv_bits(&b, wb); lv_bits(&b, hb);
  if (!s->still && (s->ids = (int)lv_bits(&b, 1))) { const int two = (int)lv_bits(&b, 4) + 2; s->idlen = (int)lv_bits(&b, 3) + two + 1; }
  lv_bits(&b, 3); // (superblocks of 128, filtered intra, intra edges)
  s->tools = s->mv = 2;
  if (!s->still) {
    lv_bits(&b, 4); // (inter-intra, masked, warped, dual filter)
    const int order = (int)lv_bits(&b, 1);
    if (order) lv_bits(&b, 2);
    if (!lv_bits(&b, 1)) s->tools = (int)lv_bits(&b, 1);
    if (s->tools > 0) { if (!lv_bits(&b, 1)) s->mv = (int)lv_bits(&b, 1); }
    if (order) s->order = (int)lv_bits(&b, 3) + 1;
  }
  s->known = b.at <= n * 8 && !s->still && !s->model;
}
// (1: a picture's header says none is made from it; 0: some may be; -1: it only shows one that's there already)
static inline int lv_av1_frame(const LvAv1Spare *s, const uint8_t *d, int n) {
  LvBits b = {d, n, 0};
  if (lv_bits(&b, 1)) return -1;
  const int type = (int)lv_bits(&b, 2), show = (int)lv_bits(&b, 1); // (0 a key frame, 1 made from others, 2 not, 3 a switch)
  if (!show) lv_bits(&b, 1);
  if (type == 3 || (type == 0 && show)) return 0;
  const int resilient = (int)lv_bits(&b, 1);
  lv_bits(&b, 1);
  int tools = s->tools;
  if (tools == 2) tools = (int)lv_bits(&b, 1);
  if (tools && s->mv == 2) lv_bits(&b, 1);
  if (s->ids) lv_bits(&b, s->idlen);
  lv_bits(&b, 1);
  lv_bits(&b, s->order);
  if (type == 1 && !resilient) lv_bits(&b, 3);
  const unsigned kept = lv_bits(&b, 8);
  return b.at <= n * 8 && show && !kept;
}
static inline int lv_av1_spare(LvAv1Spare *s, const uint8_t *d, int n) {
  int spare = 0;
  for (int at = 0; at < n;) {
    const int h = d[at], type = h >> 3 & 15, ext = h >> 2 & 1;
    uint32_t len = 0;
    at += 1 + ext;
    if (!(h & 2)) len = (uint32_t)(n > at ? n - at : 0); // (to its end)
    else for (int k = 0, more = 1; more && k < 5; k++) { if (at >= n) return 0; len |= (uint32_t)(d[at] & 127) << (7 * k); more = d[at++] >> 7; }
    if (at > n || len > (uint32_t)(n - at)) return 0;
    if (type == 1) lv_av1_seq(s, d + at, (int)len);
    else if (type == 3 || type == 6) { // (a picture, or its header)
      if (!s->known || (ext && d[at - 1] >> 5)) return 0;
      const int r = lv_av1_frame(s, d + at, (int)len);
      if (r <= 0) return 0;
      spare = 1;
    }
    at += (int)len;
  }
  return spare;
}
static inline void lv_av1_spare_new(LvAv1Spare *s, const uint8_t *av1c, int n) {
  memset(s, 0, sizeof *s);
  if (n > 4 && av1c[0] == 0x81) lv_av1_spare(s, av1c + 4, n - 4);
}

// ---- whichever it is ----
enum { LV_SPARE_NONE, LV_SPARE_AVC, LV_SPARE_HEVC, LV_SPARE_AV1 };
typedef struct { int kind, nal; LvHevcSpare hevc; LvAv1Spare av1; } LvSpare;
static inline void lv_spare_new(LvSpare *s, int kind, const uint8_t *extra, int n) {
  memset(s, 0, sizeof *s);
  s->kind = kind;
  if (kind == LV_SPARE_AVC) s->nal = n >= 7 && extra[0] == 1 ? (extra[4] & 3) + 1 : 0;
  else if (kind == LV_SPARE_HEVC) lv_hevc_spare_new(&s->hevc, extra, n);
  else if (kind == LV_SPARE_AV1) lv_av1_spare_new(&s->av1, extra, n);
}
static inline int lv_spare(LvSpare *s, const uint8_t *d, int n) {
  return !d || n <= 0 ? 0 : s->kind == LV_SPARE_AVC ? lv_avc_spare(d, n, s->nal) : s->kind == LV_SPARE_HEVC ? lv_hevc_spare(&s->hevc, d, n) : s->kind == LV_SPARE_AV1 ? lv_av1_spare(&s->av1, d, n) : 0;
}
