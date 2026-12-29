#include "subs.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MOST 6000   // (lines of one video)
#define ROWS_ 4     // (rows of one line)

typedef struct { LvSubs *s; int room; size_t used, cap; } In;
typedef struct { const char *a, *e; } Str;

static int row(const char **at, const char *end, Str *o) { // (the next line of the file, its end off)
  if (*at >= end) return 0;
  const char *p = *at, *e = memchr(p, '\n', (size_t)(end - p));
  *at = e ? e + 1 : end;
  if (!e) e = end;
  while (e > p && (e[-1] == '\r' || e[-1] == ' ')) e--;
  *o = (Str){p, e};
  return 1;
}
static int is(Str s, const char *w) { const size_t n = strlen(w); return (size_t)(s.e - s.a) >= n && !strncasecmp(s.a, w, n); }
// "1:02:03.45", "02:03.456", "00:02:03,456" as ms; -1: that's no time. *to: what's after it
static int when(const char *p, const char *e, const char **to) {
  long part[3] = {0, 0, 0}; int n = 0;
  while (p < e && *p == ' ') p++;
  for (;;) {
    if (p >= e || !isdigit((unsigned char)*p) || n == 3) return -1;
    long v = 0; int d = 0;
    while (p < e && isdigit((unsigned char)*p) && d < 6) { v = v * 10 + (*p++ - '0'); d++; }
    part[n++] = v;
    if (p < e && *p == ':') { p++; continue; }
    break;
  }
  if (n < 2) return -1;
  long s = n == 3 ? part[0] * 3600 + part[1] * 60 + part[2] : part[0] * 60 + part[1], ms = 0, unit = 100;
  if (p < e && (*p == '.' || *p == ',')) for (p++; p < e && isdigit((unsigned char)*p); p++, unit /= 10) ms += (*p - '0') * unit;
  if (to) *to = p;
  return s > 86400 ? -1 : (int)(s * 1000 + ms);
}
static void put(In *in, char c) { if (in->used + 1 < in->cap) in->s->all[in->used++] = c; }
static void add(In *in, size_t from, int a, int b, int top) { // (its text's in `all` from there on)
  char *t = in->s->all + from;
  // (what's empty of it off: at its ends, and rows with nothing in them)
  size_t n = in->used - from, o = 0; int rows = 1;
  for (size_t k = 0; k < n; k++) {
    if (t[k] == ' ' && (!o || t[o - 1] == ' ' || t[o - 1] == '\n')) continue;
    if (t[k] == '\n') { while (o && t[o - 1] == ' ') o--; if (!o || t[o - 1] == '\n') continue; if (++rows > ROWS_) break; }
    t[o++] = t[k];
  }
  while (o && (t[o - 1] == ' ' || t[o - 1] == '\n')) o--;
  in->used = from + o;
  if (!o || b <= a || in->s->n >= in->room) { in->used = from; return; }
  put(in, 0);
  in->s->l[in->s->n++] = (LvSub){a, b, t, top};
}
// ---------- ASS ----------
#define COLS 24
static int cols(Str s, Str *c, int most) { // ("Dialogue: 0,0:00:01.00,...": the columns, the last with whatever commas it has)
  int n = 0;
  const char *p = memchr(s.a, ':', (size_t)(s.e - s.a));
  if (!p) return 0;
  for (p++; n < most; ) {
    while (p < s.e && *p == ' ') p++;
    const char *e = n + 1 < most ? memchr(p, ',', (size_t)(s.e - p)) : NULL;
    c[n++] = (Str){p, e ? e : s.e};
    if (!e) break;
    p = e + 1;
  }
  return n;
}
static int same(Str s, const char *w) { while (s.e > s.a && s.e[-1] == ' ') s.e--; return (size_t)(s.e - s.a) == strlen(w) && !strncasecmp(s.a, w, strlen(w)); }
static const char *code(const char *a, const char *e, const char *w) { // ("\an" in "{\an8\pos(1,2)}": what follows it)
  const size_t n = strlen(w);
  for (const char *p = a; p + 1 + n <= e; p++) if (*p == '\\' && !strncmp(p + 1, w, n)) return p + 1 + n;
  return NULL;
}
static void ass_read(In *in, const char *text, const char *end) {
  int from = 1, to = 2, style = 3, words = 9, ncols = 10, high = 288, tops = 0;
  int sname = 0, salign = 18, old = 0; // (old: a [V4 Styles], where 5 to 7 are the head)
  char top[24][48];
  Str r, c[COLS];
  for (const char *at = text; row(&at, end, &r); ) {
    if (is(r, "PlayResY:")) { const int v = atoi(r.a + 9); if (v > 0) high = v; continue; }
    if (is(r, "[V4 Styles]")) { old = 1; continue; }
    if (is(r, "Format:")) {
      const int n = cols(r, c, COLS);
      int ev = -1;
      for (int k = 0; k < n; k++) if (same(c[k], "Text")) ev = k;
      for (int k = 0; k < n; k++) {
        if (ev >= 0) { if (same(c[k], "Start")) from = k; else if (same(c[k], "End")) to = k; else if (same(c[k], "Style")) style = k; }
        else if (same(c[k], "Name")) sname = k; else if (same(c[k], "Alignment")) salign = k;
      }
      if (ev >= 0) { words = ev; ncols = n; }
      continue;
    }
    if (is(r, "Style:")) {
      const int n = cols(r, c, COLS);
      if (sname < n && salign < n && tops < 24 && c[sname].e - c[sname].a < 48) {
        const int al = atoi(c[salign].a);
        if (old ? al >= 5 && al <= 7 : al >= 7) { snprintf(top[tops], sizeof top[0], "%.*s", (int)(c[sname].e - c[sname].a), c[sname].a); tops++; }
      }
      continue;
    }
    if (!is(r, "Dialogue:") || cols(r, c, ncols < COLS ? ncols : COLS) < ncols || words >= ncols || words >= COLS || from >= COLS || to >= COLS || style >= COLS) continue;
    const int a = when(c[from].a, c[from].e, NULL), b = when(c[to].a, c[to].e, NULL);
    if (a < 0 || b <= a) continue;
    int head = 0, placed = 0, drawn = 0, sign = 0;
    for (int k = 0; k < tops; k++) head |= same(c[style], top[k]);
    const size_t start = in->used;
    for (const char *p = c[words].a; p < c[words].e; p++) {
      if (*p == '{') {
        const char *q = memchr(p, '}', (size_t)(c[words].e - p)), *v;
        if (!q) break;
        if ((v = code(p, q, "an")) && isdigit((unsigned char)*v)) head = *v >= '7';
        else if ((v = code(p, q, "a")) && isdigit((unsigned char)*v)) { const int k = atoi(v); head = k >= 5 && k <= 7; }
        if ((v = code(p, q, "pos(")) || (v = code(p, q, "move("))) { placed = 1; const char *y = memchr(v, ',', (size_t)(q - v)); if (y) head = atof(y + 1) < high / 2.0; }
        if ((v = code(p, q, "p")) && isdigit((unsigned char)*v)) drawn = *v != '0'; // (a shape, not words)
        // (set into the picture: turned, stretched, cut. A sign, often one a frame: not words to be read under it)
        sign |= code(p, q, "fr") != NULL || code(p, q, "fsc") != NULL || code(p, q, "fa") != NULL || code(p, q, "clip") != NULL || code(p, q, "iclip") != NULL;
        p = q;
        continue;
      }
      if (drawn) continue;
      if (*p == '\\' && p + 1 < c[words].e && (p[1] == 'N' || p[1] == 'n' || p[1] == 'h')) { put(in, p[1] == 'h' ? ' ' : '\n'); p++; continue; }
      put(in, (unsigned char)*p < 32 ? ' ' : *p);
    }
    if (placed && sign) in->used = start; else add(in, start, a, b, head);
  }
}
// ---------- WebVTT, SRT ----------
static void vtt_read(In *in, const char *text, const char *end) {
  static const struct { const char *w; char c; } ENT[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&nbsp;", ' '}, {"&quot;", '"'}, {"&#39;", '\''}, {"&lrm;", 0}, {"&rlm;", 0}};
  Str r;
  for (const char *at = text; row(&at, end, &r); ) {
    const char *p, *q = r.a;
    const int a = when(r.a, r.e, &q);
    if (a < 0) continue;
    for (p = q; p < r.e && *p == ' '; p++) {}
    if (r.e - p < 3 || strncmp(p, "-->", 3)) continue;
    const int b = when(p + 3, r.e, &q);
    int top = 0;
    for (p = q; p + 5 < r.e; p++) if (!strncmp(p, "line:", 5)) { const int v = atoi(p + 5); const char *c = p + 5; while (c < r.e && (isdigit((unsigned char)*c) || *c == '-' || *c == '.')) c++; top = c < r.e && *c == '%' ? v < 50 : v >= 0 && v < 8; }
    const size_t start = in->used;
    while (row(&at, end, &r) && r.e > r.a) {
      if (in->used > start) put(in, '\n');
      for (p = r.a; p < r.e; p++) {
        const char *g;
        if (*p == '<' && (g = memchr(p, '>', (size_t)(r.e - p)))) { p = g; continue; }
        if (*p == '{' && p + 1 < r.e && p[1] == '\\' && (g = memchr(p, '}', (size_t)(r.e - p)))) { if (g - p > 4 && !strncmp(p, "{\\an", 4)) top = p[4] >= '7'; p = g; continue; }
        if (*p == '&') {
          size_t k = 0;
          while (k < sizeof ENT / sizeof *ENT && ((size_t)(r.e - p) < strlen(ENT[k].w) || strncmp(p, ENT[k].w, strlen(ENT[k].w)))) k++;
          if (k < sizeof ENT / sizeof *ENT) { if (ENT[k].c) put(in, ENT[k].c); p += strlen(ENT[k].w) - 1; continue; }
        }
        put(in, (unsigned char)*p < 32 ? ' ' : *p);
      }
    }
    if (b > a) add(in, start, a, b, top); else in->used = start;
  }
}
static int by_time(const void *a, const void *b) {
  const LvSub *p = a, *q = b;
  return p->from != q->from ? (p->from > q->from) - (p->from < q->from) : p->to != q->to ? (p->to > q->to) - (p->to < q->to) : (p->text > q->text) - (p->text < q->text);
}
LvSubs *lv_subs_read(const char *text, size_t n) {
  if (!text) return NULL;
  if (n > 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) { text += 3; n -= 3; }
  const char *end = text + n;
  int ass = 0, most = 0;
  Str r;
  for (const char *at = text; row(&at, end, &r) && most <= MOST; ) {
    ass |= is(r, "[Script Info]") || is(r, "[Events]");
    for (const char *p = r.a; p + 3 <= r.e && p < r.a + 40; p++) if (!strncmp(p, "-->", 3)) { most++; break; }
    most += is(r, "Dialogue:");
  }
  if (!most) return NULL;
  In in = {calloc(1, sizeof(LvSubs)), most < MOST ? most : MOST, 0, n + 2};
  if (!in.s) return NULL;
  in.s->l = malloc((size_t)in.room * sizeof *in.s->l);
  in.s->all = malloc(in.cap);
  if (!in.s->l || !in.s->all) { lv_subs_free(in.s); return NULL; }
  if (ass) ass_read(&in, text, end); else vtt_read(&in, text, end);
  LvSubs *s = in.s;
  if (s->n) qsort(s->l, (size_t)s->n, sizeof *s->l, by_time);
  // (the same words on two layers, or again as they end: one line)
  int o = 0;
  for (int k = 0; k < s->n; k++) {
    int one = -1;
    for (int i = o - 1; i >= 0 && i >= o - 6 && one < 0; i--) if (s->l[i].top == s->l[k].top && s->l[k].from <= s->l[i].to + 60 && !strcmp(s->l[i].text, s->l[k].text)) one = i;
    if (one >= 0) { if (s->l[k].to > s->l[one].to) s->l[one].to = s->l[k].to; } else s->l[o++] = s->l[k];
  }
  s->n = o;
  for (int k = 0; k < o; k++) if (s->l[k].to - s->l[k].from > s->longest) s->longest = s->l[k].to - s->l[k].from;
  if (!o) { lv_subs_free(s); return NULL; }
  char *less = malloc(in.used + 1); // (a file is mostly how it looks: only the words are kept)
  if (less) { memcpy(less, s->all, in.used); for (int k = 0; k < o; k++) s->l[k].text = less + (s->l[k].text - s->all); free(s->all); s->all = less; }
  return s;
}
void lv_subs_free(LvSubs *s) { if (s) { free(s->l); free(s->all); free(s); } }
int lv_subs_at(const LvSubs *s, int ms, int *l, int most) {
  int lo = 0, n = 0;
  if (!s) return 0;
  for (int hi = s->n; lo < hi;) { const int m = (lo + hi) / 2; if (s->l[m].from <= ms) lo = m + 1; else hi = m; }
  for (int k = lo - 1; k >= 0 && s->l[k].from + s->longest > ms && n < most; k--) if (s->l[k].to > ms) l[n++] = k;
  for (int a = 0, b = n - 1; a < b; a++, b--) { const int t = l[a]; l[a] = l[b]; l[b] = t; }
  return n;
}

// ---------- where they are ----------
int lv_subs_may(const char *page) { return page && (!strncmp(page, "https://hstream.moe/hentai/", 27) || !strncmp(page, "https://hentaverse.com/video/", 29)); }
int lv_subs_url(const char *file, char *out, size_t cap) {
  if (!file || strncmp(file, "https://", 8)) return 0;
  const char *e = strstr(file, "/x264."), *r = strstr(file, "/renditions/"); // (HStream: beside the video; Hentaverse: a folder on)
  if (e && strstr(e, ".mp4") && !strchr(e + 1, '/')) return snprintf(out, cap, "%.*s/eng.ass", (int)(e - file), file) < (int)cap;
  if (r && !strncmp(file, "https://cdn.hentaverse.com/", 27)) return snprintf(out, cap, "%.*s/subtitles/en.vtt", (int)(r - file), file) < (int)cap;
  return 0;
}
