#include "hls.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TS = 188, PICS = 0x100, SOUND = 0x101, TABLE = 0x1000, MOST_PIECES = 20000 };
#define LEAST (512 * 1024) // (a place is at least this wide: the shortest piece is still a whole picture)

typedef struct { uint32_t url; int key; uint8_t iv[16]; int64_t at; } Piece; // (its address in the list's text; at: µs)
typedef struct { char *txt, *base; Piece *p; int n; int64_t all; } List;
struct LvHls { List l[2]; char *key[64]; int nkeys, apart; int64_t *from; };

// ---------- the lists ----------
int lv_hls_is(const char *url) {
  const char *e = url ? url + strcspn(url, "?#") : NULL;
  return e && e - url > 5 && !memcmp(e - 5, ".m3u8", 5);
}
// (an address in a list, from the list's own on)
static int join(const char *base, const char *rel, char *out, size_t cap) {
  const char *s = strstr(base, "://"), *end = base + strcspn(base, "?#"), *host = s ? s + 3 : NULL;
  int n;
  if (!host || !rel[0]) return 0;
  const char *path = host + strcspn(host, "/?#"), *last = path;
  for (const char *c = path; c < end; c++) if (*c == '/') last = c + 1;
  if (!strncmp(rel, "http://", 7) || !strncmp(rel, "https://", 8)) n = snprintf(out, cap, "%s", rel);
  else if (!strncmp(rel, "//", 2)) n = snprintf(out, cap, "%.*s%s", (int)(s + 1 - base), base, rel);
  else if (rel[0] == '/') n = snprintf(out, cap, "%.*s%s", (int)(path - base), base, rel);
  else if (strstr(rel, "://") || !strncmp(rel, "data:", 5)) return 0;
  else n = snprintf(out, cap, "%.*s%s%s", (int)(last - base), base, last == path ? "/" : "", rel);
  return n > 0 && (size_t)n < cap;
}
// (one of a tag's own: NAME=value or NAME="value". 1, its length cut to cap)
static int said(const char *tag, const char *name, char *out, size_t cap) {
  const char *p = strchr(tag, ':');
  const size_t len = strlen(name);
  out[0] = 0;
  while (p && *p) {
    p += strspn(p, ":, \t");
    const char *eq = p + strcspn(p, "=,\r\n");
    if (*eq != '=') return 0;
    const char *v = eq + 1, *e;
    if (*v == '"') { v++; e = v + strcspn(v, "\"\r\n"); } else e = v + strcspn(v, ",\r\n");
    if ((size_t)(eq - p) == len && !memcmp(p, name, len)) { snprintf(out, cap, "%.*s", (int)(e - v), v); return 1; }
    p = *e == '"' ? e + 1 : e;
    if (*p == '\r' || *p == '\n') return 0;
  }
  return 0;
}
static const char *line_after(const char *p) { p += strcspn(p, "\r\n"); return p + strspn(p, "\r\n"); }
static int is(const char *p, const char *tag) { return !strncmp(p, tag, strlen(tag)); }
static const char *begun(const char *t) { // (a list's first line)
  if (!t) return NULL;
  if (!strncmp(t, "\xEF\xBB\xBF", 3)) t += 3;
  t += strspn(t, " \r\n\t");
  return is(t, "#EXTM3U") ? t : NULL;
}
int lv_hls_pick(const char *txt, const char *url, int most, char *pics, char *sound, size_t cap, int *rate) {
  const char *t = begun(txt), *best = NULL, *bu = NULL;
  char v[1024], group[80] = "";
  int bh = 0, bb = 0, bk = 0, any = 0;
  pics[0] = sound[0] = 0; *rate = 0;
  if (!t) return -1;
  for (const char *p = t; *p; p = line_after(p)) {
    if (is(p, "#EXTINF")) return 0;
    if (!is(p, "#EXT-X-STREAM-INF:")) continue;
    any = 1;
    const char *u = line_after(p);
    while (*u == '#') u = line_after(u);
    if (!*u) break;
    int w = 0, h = 0;
    if (said(p, "RESOLUTION", v, sizeof v)) sscanf(v, "%dx%d", &w, &h);
    const int b = said(p, "BANDWIDTH", v, sizeof v) ? atoi(v) : 0;
    if (w > 0 && h > w) h = w; // (upright: as wide as it's tall else)
    int kind = 1; // (what decodes it: 2 the hardware, 1 it isn't said or it isn't the hardware, 0 nothing in pieces like these)
    if (said(p, "CODECS", v, sizeof v)) {
      if (strstr(v, "avc1") || strstr(v, "avc3")) kind = 2;
      else if (strstr(v, "av01") || strstr(v, "vp09")) kind = 0;
      else if (!strstr(v, "hvc1") && !strstr(v, "hev1")) continue; // (its sound alone)
    }
    if (!kind) continue;
    // (the kind first; then what's within `most`, the bigger the better; then the lighter)
    const int in = !h || h <= most, bin = !bh || bh <= most;
    const int more = !best || kind > bk || (kind == bk && (in != bin ? in : h != bh ? (in ? h > bh : h < bh) : b && b < bb));
    if (more) { best = p; bu = u; bh = h; bb = b; bk = kind; }
  }
  if (!best) return any ? -1 : strstr(t, "#EXT-X-TARGETDURATION") ? 0 : -1;
  snprintf(v, sizeof v, "%.*s", (int)strcspn(bu, "\r\n"), bu);
  if (!join(url, v, pics, cap)) return -1;
  *rate = bb;
  if (!said(best, "AUDIO", group, sizeof group)) return 1;
  int had = -1;
  for (const char *p = t; *p; p = line_after(p)) {
    char g[80], l[24], d[8], u[1024];
    if (!is(p, "#EXT-X-MEDIA:") || !said(p, "TYPE", g, sizeof g) || strcmp(g, "AUDIO") || !said(p, "GROUP-ID", g, sizeof g) || strcmp(g, group)) continue;
    said(p, "LANGUAGE", l, sizeof l);
    said(p, "DEFAULT", d, sizeof d);
    const int good = (!strncmp(l, "ja", 2) || !strncmp(l, "jpn", 3)) * 2 + !strcmp(d, "YES");
    if (good <= had) continue;
    had = good;
    sound[0] = 0;
    if (said(p, "URI", u, sizeof u) && !join(url, u, sound, cap)) return -1;
  }
  return 1;
}

static int hex(const char *s, uint8_t *b, int n) { // (0x..., as a number: what's before it is nought)
  if (s[0] != '0' || (s[1] | 32) != 'x') return 0;
  s += 2;
  const int len = (int)strspn(s, "0123456789abcdefABCDEF");
  if (!len || s[len] || len > n * 2) return 0;
  memset(b, 0, (size_t)n);
  for (int k = 0; k < len; k++) {
    const char c = s[len - 1 - k];
    b[n - 1 - k / 2] |= (uint8_t)((c <= '9' ? c - '0' : (c | 32) - 'a' + 10) << (k & 1 ? 4 : 0));
  }
  return 1;
}
static void number(uint8_t *iv, uint32_t n) { memset(iv, 0, 16); iv[12] = (uint8_t)(n >> 24); iv[13] = (uint8_t)(n >> 16); iv[14] = (uint8_t)(n >> 8); iv[15] = (uint8_t)n; }
static int list_read(LvHls *h, List *l, const char *txt, const char *url, const char **why) {
  const char *const t = begun(txt);
  int cap = 0, key = -1, own = 0, whole = 0;
  uint32_t seq = 0;
  uint8_t iv[16];
  double dur = -1;
  char v[1024], u[2048];
  *why = "The site's list of the video's pieces can't be read";
  if (!t || !(l->txt = strdup(t)) || !(l->base = strdup(url))) return 0;
  for (char *p = l->txt; *p;) {
    char *const next = (char *)line_after(p);
    p[strcspn(p, "\r\n")] = 0;
    if (is(p, "#EXTINF:")) dur = strtod(p + 8, NULL);
    else if (is(p, "#EXT-X-MEDIA-SEQUENCE:")) seq = (uint32_t)strtoul(p + 22, NULL, 10);
    else if (is(p, "#EXT-X-ENDLIST") || is(p, "#EXT-X-PLAYLIST-TYPE:VOD")) whole = 1;
    else if (is(p, "#EXT-X-MAP") || is(p, "#EXT-X-BYTERANGE")) { *why = "The video comes in pieces of a kind the Vita can't read"; return 0; }
    else if (is(p, "#EXT-X-KEY:")) {
      said(p, "METHOD", v, sizeof v);
      if (!strcmp(v, "NONE")) key = -1;
      else {
        if (strcmp(v, "AES-128") || (said(p, "KEYFORMAT", v, sizeof v) && strcmp(v, "identity")) || !said(p, "URI", v, sizeof v) || !join(url, v, u, sizeof u)) { *why = "The site locks its video"; return 0; }
        own = said(p, "IV", v, sizeof v);
        if (own && !hex(v, iv, 16)) return 0;
        for (key = 0; key < h->nkeys && strcmp(h->key[key], u);) key++;
        if (key == h->nkeys) { if (key == (int)(sizeof h->key / sizeof *h->key) || !(h->key[key] = strdup(u))) return 0; h->nkeys++; }
      }
    } else if (p[0] && p[0] != '#') {
      if (l->n == cap) {
        Piece *q = realloc(l->p, (size_t)(cap + 256) * sizeof *q);
        if (!q || cap >= MOST_PIECES) { if (q) l->p = q; *why = q ? "The video is too long" : "Not enough memory"; return 0; }
        l->p = q; cap += 256;
      }
      if (!(dur >= 0 && dur < 3600)) return 0;
      Piece *q = &l->p[l->n++];
      *q = (Piece){.url = (uint32_t)(p - l->txt), .key = key, .at = l->all};
      if (key >= 0) { if (own) memcpy(q->iv, iv, 16); else number(q->iv, seq); }
      l->all += (int64_t)(dur * 1e6 + 0.5);
      dur = -1;
      seq++;
    }
    p = next;
  }
  if (l->n && l->all > 0 && !whole) *why = "It's sent live: there's no end to it yet";
  return l->n && l->all > 0 && whole;
}
LvHls *lv_hls_new(const char *pics, const char *pics_url, const char *sound, const char *sound_url, int rate, const char **why) {
  const char *none;
  LvHls *h = calloc(1, sizeof *h);
  if (!why) why = &none;
  if (!h) { *why = "Not enough memory"; return NULL; }
  h->apart = sound != NULL;
  if (!list_read(h, &h->l[0], pics, pics_url, why) || (sound && !list_read(h, &h->l[1], sound, sound_url, why))) { lv_hls_free(h); return NULL; }
  const List *l = &h->l[0];
  if (!(h->from = malloc((size_t)(l->n + 1) * sizeof *h->from))) { *why = "Not enough memory"; lv_hls_free(h); return NULL; }
  // (twice what it says it takes at the most; and that isn't always so, so more than any site sends)
  const double each = ((double)rate * 2 > 12e6 ? (double)rate * 2 : 12e6) / 8e6; // (bytes a µs)
  int64_t at = 0;
  for (int k = 0; k <= l->n; k++) {
    h->from[k] = at;
    if (k == l->n) break;
    int64_t n = (int64_t)((double)((k + 1 < l->n ? l->p[k + 1].at : l->all) - l->p[k].at) * each);
    if (n < LEAST) n = LEAST;
    at += (n + TS - 1) / TS * TS;
  }
  return h;
}
void lv_hls_free(LvHls *h) {
  if (!h) return;
  for (int k = 0; k < 2; k++) { free(h->l[k].txt); free(h->l[k].base); free(h->l[k].p); }
  for (int k = 0; k < h->nkeys; k++) free(h->key[k]);
  free(h->from);
  free(h);
}
int64_t lv_hls_ms(const LvHls *h) { return h->l[0].all / 1000; }
int lv_hls_places(const LvHls *h) { return h->l[0].n; }
int64_t lv_hls_from(const LvHls *h, int k) { return h->from[k < 0 ? 0 : k > h->l[0].n ? h->l[0].n : k]; }
int64_t lv_hls_at(const LvHls *h, int k) { return (k >= h->l[0].n ? h->l[0].all : h->l[0].p[k < 0 ? 0 : k].at) / 1000; }
int lv_hls_of(const LvHls *h, int64_t pos) {
  int lo = 0, hi = h->l[0].n - 1;
  while (lo < hi) { const int m = (lo + hi + 1) / 2; if (h->from[m] <= pos) lo = m; else hi = m - 1; }
  return lo;
}
static int piece_at(const List *l, int64_t us) { // (the one that's played then)
  int lo = 0, hi = l->n - 1;
  while (lo < hi) { const int m = (lo + hi + 1) / 2; if (l->p[m].at <= us) lo = m; else hi = m - 1; }
  return lo;
}
int lv_hls_when(const LvHls *h, int64_t ms) { return piece_at(&h->l[0], ms * 1000); }
static int64_t begins_at(const LvHls *h, int k) { return k <= 0 ? INT64_MIN : k >= h->l[0].n ? INT64_MAX : h->l[0].p[k].at; } // (the first and the last take what's before and after them, too)
int lv_hls_sounds(const LvHls *h, int k, int *first) {
  const List *s = &h->l[1];
  *first = 0;
  if (!h->apart) return 0;
  const int64_t to = begins_at(h, k + 1);
  const int a = *first = k ? piece_at(s, begins_at(h, k)) : 0;
  int n = 1;
  while (a + n < s->n && s->p[a + n].at < to && n < LV_HLS_SNDS) n++;
  return n;
}
int lv_hls_same(const LvHls *a, const LvHls *b) {
  if (a->apart != b->apart) return 0;
  for (int s = 0; s <= a->apart; s++) {
    if (a->l[s].n != b->l[s].n || a->l[s].all != b->l[s].all) return 0;
    for (int k = 0; k < a->l[s].n; k++) if (a->l[s].p[k].at != b->l[s].p[k].at) return 0;
  }
  return !memcmp(a->from, b->from, (size_t)(a->l[0].n + 1) * sizeof *a->from);
}

// ---------- the pieces ----------
int lv_hls_url(const LvHls *h, int sound, int i, char *out, size_t cap) {
  const List *l = &h->l[sound];
  return i >= 0 && i < l->n && join(l->base, l->txt + l->p[i].url, out, cap);
}
const char *lv_hls_locked(const LvHls *h, int sound, int i) { const int k = i >= 0 && i < h->l[sound].n ? h->l[sound].p[i].key : -1; return k < 0 ? NULL : h->key[k]; }
static int rows(const uint8_t *b, size_t n) { return n >= TS && b[0] == 0x47 && (n < 2 * TS || b[TS] == 0x47); }
int lv_hls_open(const LvHls *h, int sound, int i, const uint8_t *key, uint8_t *b, size_t *n) {
  const Piece *p = &h->l[sound].p[i];
  if (p->key >= 0) {
    EVP_CIPHER_CTX *c = key ? EVP_CIPHER_CTX_new() : NULL;
    int out = 0, ok = c && *n < 1u << 30 && EVP_DecryptInit_ex(c, EVP_aes_128_cbc(), NULL, key, p->iv) == 1;
    if (ok) { EVP_CIPHER_CTX_set_padding(c, 0); ok = EVP_DecryptUpdate(c, b, &out, b, (int)(*n / 16 * 16)) == 1; } // (what it was filled up with goes with what isn't a whole packet)
    EVP_CIPHER_CTX_free(c);
    if (!ok) return -1;
    *n = (size_t)out;
  }
  *n = *n / TS * TS;
  return rows(b, *n) ? 0 : -1;
}

static uint32_t crc(const uint8_t *b, int n) { // (as MPEG's tables end)
  uint32_t c = 0xFFFFFFFF;
  while (n--) { c ^= (uint32_t)*b++ << 24; for (int k = 0; k < 8; k++) c = c & 0x80000000u ? c << 1 ^ 0x04C11DB7 : c << 1; }
  return c;
}
static int pid_of(const uint8_t *p) { return (p[1] & 31) << 8 | p[2]; }
static void pid_set(uint8_t *p, int pid) { p[1] = (uint8_t)((p[1] & 0xE0) | pid >> 8); p[2] = (uint8_t)pid; }
// (a table that begins in this packet: where its section is, and how long what's here of it. NULL: none does)
static const uint8_t *table(const uint8_t *p, int id, int *n) {
  if (!(p[1] & 0x40) || !(p[3] & 0x10)) return NULL;
  int at = 4 + (p[3] & 0x20 ? 1 + p[4] : 0);
  if (at >= TS) return NULL;
  at += 1 + p[at];
  if (at + 12 > TS || p[at] != id) return NULL;
  *n = 3 + ((p[at + 1] & 15) << 8 | p[at + 2]) - 4; // (without its sum)
  if (*n > TS - at) *n = TS - at;
  return p + at;
}
static int wanted(int type, int sound) { return sound ? type == 0x0F || type == 0x11 || type == 3 || type == 4 || type == 0x81 || type == 0x87 : type == 0x1B || type == 0x24 || type == 2 || type == 1 || type == 0x10; }
static int stream_in(const uint8_t *b, size_t n, int sound, int *type) { // (its pictures' or its sound's packets: their number. -1: none said)
  int map = -1, len;
  for (size_t at = 0; at + TS <= n && at < 400 * TS; at += TS) {
    const uint8_t *p = b + at, *t;
    if (p[0] != 0x47) return -1;
    if (map < 0 && pid_of(p) == 0 && (t = table(p, 0, &len))) for (int k = 8; k + 4 <= len && map < 0; k += 4) if (t[k] << 8 | t[k + 1]) map = (t[k + 2] & 31) << 8 | t[k + 3];
    if (map < 0 || pid_of(p) != map || !(t = table(p, 2, &len))) continue;
    for (int k = 12 + ((t[10] & 15) << 8 | t[11]); k + 5 <= len; k += 5 + ((t[k + 3] & 15) << 8 | t[k + 4]))
      if (wanted(t[k], sound)) { *type = t[k]; return (t[k + 1] & 31) << 8 | t[k + 2]; }
    return -1;
  }
  return -1;
}
static void table_put(uint8_t *p, int pid, int turn, const uint8_t *t, int n) {
  memset(p, 0xFF, TS);
  p[0] = 0x47; p[1] = (uint8_t)(0x40 | pid >> 8); p[2] = (uint8_t)pid; p[3] = (uint8_t)(0x10 | (turn & 15)); p[4] = 0;
  memcpy(p + 5, t, (size_t)n);
  const uint32_t c = crc(t, n);
  for (int k = 0; k < 4; k++) p[5 + n + k] = (uint8_t)(c >> (24 - 8 * k));
}
int lv_hls_make(const LvHls *h, int k, const uint8_t *pics, size_t n, const uint8_t *const *snd, const size_t *sn, uint8_t **out, size_t *on) {
  const size_t wide = (size_t)(h->from[k + 1] - h->from[k]);
  int first, nsnd = lv_hls_sounds(h, k, &first), type = 0, stype = 0;
  size_t all = n;
  *out = NULL; *on = 0;
  if (!rows(pics, n) || n % TS) return -2;
  for (int i = 0; i < nsnd; i++) { if (!rows(snd[i], sn[i]) || sn[i] % TS) return -2; all += sn[i]; }
  uint8_t *o = malloc(all + 2 * TS);
  if (!o) return -1;
  size_t w = 0;
  if (!nsnd) { memcpy(o, pics, n); w = n; }
  else {
    const int pid = stream_in(pics, n, 0, &type);
    int spid = -1, i = 0, next = 0;
    for (int j = 0; j < nsnd; j++) { const int t = stream_in(snd[j], sn[j], 1, &stype); if (t < 0) { free(o); return -2; } if (!j) spid = t; }
    if (pid < 0) { free(o); return -2; }
    // (its two tables: the pictures under one number, the sound under another, whatever they had)
    const uint8_t pat[] = {0, 0xB0, 13, 0, 1, 0xC1, 0, 0, 0, 1, 0xE0 | TABLE >> 8, TABLE & 255};
    const uint8_t pmt[] = {2, 0xB0, 23, 0, 1, 0xC1, 0, 0, 0xE0 | PICS >> 8, PICS & 255, 0xF0, 0, (uint8_t)type, 0xE0 | PICS >> 8, PICS & 255, 0xF0, 0, (uint8_t)stype, 0xE0 | SOUND >> 8, SOUND & 255, 0xF0, 0};
    table_put(o, 0, k, pat, sizeof pat);
    table_put(o + TS, TABLE, k, pmt, sizeof pmt);
    w = 2 * TS;
    const int64_t a = begins_at(h, k), b = begins_at(h, k + 1), at = h->l[0].p[k].at, end = k + 1 < h->l[0].n ? h->l[0].p[k + 1].at : h->l[0].all;
    size_t np = 0, p = 0; // (how many packets its pictures have; how far they've gone in)
    for (size_t q = 0; q < n; q += TS) np += pid_of(pics + q) == pid;
    size_t seen = 0;
    // (each piece of sound's own parts, one after the other: what time each is of goes by how many there are, so the two
    //  places a piece is shared by take each part once, whichever of them is made first)
    for (; i < nsnd; i++) {
      const Piece *s = &h->l[1].p[first + i];
      const int64_t len = (first + i + 1 < h->l[1].n ? h->l[1].p[first + i + 1].at : h->l[1].all) - s->at;
      const int id = i ? stream_in(snd[i], sn[i], 1, &stype) : spid;
      int parts = 0, part = -1, take = 0;
      for (size_t q = 0; q < sn[i]; q += TS) parts += pid_of(snd[i] + q) == id && (snd[i][q + 1] & 0x40);
      for (size_t q = 0; q < sn[i]; q += TS) {
        const uint8_t *r = snd[i] + q;
        if (pid_of(r) != id) continue;
        if (r[1] & 0x40) {
          part++;
          const int64_t t = s->at + len * part / (parts ? parts : 1);
          take = t >= a && t < b;
          // (the pictures of up to then, less a little: the sound's there before it's wanted)
          const double far = take && end > at ? (double)(t - 300000 - at) / (double)(end - at) : 0;
          next = far <= 0 ? next : far >= 1 ? (int)np : (int)((double)np * far);
        }
        if (!take) continue;
        for (; p < n && seen < (size_t)next; p += TS) if (pid_of(pics + p) == pid) { memcpy(o + w, pics + p, TS); pid_set(o + w, PICS); w += TS; seen++; }
        memcpy(o + w, r, TS);
        pid_set(o + w, SOUND);
        w += TS;
      }
    }
    for (; p < n; p += TS) if (pid_of(pics + p) == pid) { memcpy(o + w, pics + p, TS); pid_set(o + w, PICS); w += TS; }
  }
  if (w > wide) { free(o); return -2; }
  *out = o; *on = w;
  return 0;
}
void lv_hls_empty(uint8_t *b, int64_t pos, int n) {
  static const uint8_t HEAD[4] = {0x47, 0x1F, 0xFF, 0x10};
  if (n <= 0) return;
  memset(b, 0xFF, (size_t)n);
  int64_t p = pos / TS * TS;
  for (; p < pos + n; p += TS) for (int k = 0; k < 4; k++) if (p + k >= pos && p + k < pos + n) b[p + k - pos] = HEAD[k];
}
