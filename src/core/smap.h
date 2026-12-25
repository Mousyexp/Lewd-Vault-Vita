// Words to numbers: a small table for looking things up by their path, their id or their name. The words are the
// caller's and stay where they are; of two that are the same, the first one's number stays.
// (paths: 1, "Clips/a.mp4" and "clips/A.mp4" are the same one, as they are on the memory card and on the PC)
#pragma once
#include <stdlib.h>
#include <string.h>

typedef struct { const char **k; int *v; int cap, n, paths; } SMap;

// The next letter of a path, small: ASCII, Latin, Greek and Cyrillic, the ones exFAT and Windows take for the same
static inline unsigned smap_letter(const unsigned char **p) {
  const unsigned char *s = *p;
  unsigned c = *s++;
  if (c < 0x80) { *p = s; return c >= 'A' && c <= 'Z' ? c + 32 : c; }
  if (c >= 0xC2 && c < 0xE0 && (*s & 0xC0) == 0x80) {
    c = (c & 31) << 6 | (*s++ & 63);
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) c += 32;
    else if (c >= 0x400 && c <= 0x40F) c += 80;
    else if ((c >= 0x100 && c <= 0x137 && c != 0x130 && c != 0x131) || (c >= 0x14A && c <= 0x177)) c |= 1;
    else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) c += c & 1;
    *p = s;
    return c + 256;
  }
  *p = s;
  return c;
}
static inline int smap_same(const SMap *m, const char *a, const char *b) {
  if (!m->paths) return !strcmp(a, b);
  const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
  while (*x && *y) if (*x == *y && *x < 0x80) x++, y++; else if (smap_letter(&x) != smap_letter(&y)) return 0;
  return *x == *y;
}
static inline unsigned smap_hash(const SMap *m, const char *s) {
  unsigned h = 2166136261u;
  const unsigned char *p = (const unsigned char *)s;
  if (m->paths) while (*p) h = (h ^ smap_letter(&p)) * 16777619u; else while (*p) h = (h ^ *p++) * 16777619u;
  return h ^ h >> 15;
}
// (room for n of them to begin with. 0, or -1: no memory)
static inline int smap_init(SMap *m, int n, int paths) {
  m->cap = 64;
  while (m->cap < n * 2 + 2) m->cap *= 2;
  m->k = calloc((size_t)m->cap, sizeof *m->k);
  m->v = malloc((size_t)m->cap * sizeof *m->v);
  m->n = 0;
  m->paths = paths;
  if (m->k && m->v) return 0;
  free(m->k); free(m->v);
  memset(m, 0, sizeof *m);
  return -1;
}
static inline void smap_free(SMap *m) { free(m->k); free(m->v); memset(m, 0, sizeof *m); }
static inline int smap_at(const SMap *m, const char *k) { // (its place, or the free one it'd have)
  unsigned i = smap_hash(m, k) & (unsigned)(m->cap - 1);
  while (m->k[i] && !smap_same(m, m->k[i], k)) i = (i + 1) & (unsigned)(m->cap - 1);
  return (int)i;
}
static inline int smap_get(const SMap *m, const char *k) { // (-1: it isn't in it)
  if (!m->cap) return -1;
  const int i = smap_at(m, k);
  return m->k[i] ? m->v[i] : -1;
}
static inline int smap_put(SMap *m, const char *k, int v) { // (0, or -1: no memory for it)
  if (!m->cap && smap_init(m, 0, m->paths) != 0) return -1;
  if ((m->n + 1) * 2 > m->cap) {
    SMap b;
    if (smap_init(&b, m->cap, m->paths) != 0) return -1;
    for (int i = 0; i < m->cap; i++) if (m->k[i]) { const int j = smap_at(&b, m->k[i]); b.k[j] = m->k[i]; b.v[j] = m->v[i]; }
    b.n = m->n;
    free(m->k); free(m->v);
    *m = b;
  }
  const int i = smap_at(m, k);
  if (!m->k[i]) { m->k[i] = k; m->v[i] = v; m->n++; }
  return 0;
}
static inline void smap_set(SMap *m, const char *k, int v) { // (one that's in it: another number)
  const int i = m->cap ? smap_at(m, k) : -1;
  if (i >= 0 && m->k[i]) m->v[i] = v;
}
