// Two-way Favourites: two lists of favourites (favorites.tsv's lines: kind, site, title, page, ...)
// made one, knowing the list both last agreed on (the base). A favourite is the same one when its
// kind and page are. One added on either side is kept; one removed on either side (in the base, gone
// from that side) is removed; the rest stay as this side has them. The other side's new ones come
// first (the list is newest first), then this side's, in its order. Plain C, tested on the PC too
// (tests/favmerge_test.c).
#include "favmerge.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct { const char *line, *page; int n, nkind, npage; uint64_t h; } FmLine; // (its kind: the line's first nkind characters)
typedef struct { char *text; FmLine *v; int n; } FmList;

// (what makes it the same one: its first field and its fourth, the page. 0, or -1: not a favourite)
static int fm_key(FmLine *x) {
  const char *t[4] = {x->line}, *end = x->line + x->n;
  for (int k = 1; k < 4; k++) { const char *p = memchr(t[k - 1], '\t', (size_t)(end - t[k - 1])); if (!p) return -1; t[k] = p + 1; }
  const char *e = memchr(t[3], '\t', (size_t)(end - t[3]));
  x->nkind = (int)(t[1] - 1 - x->line);
  x->page = t[3]; x->npage = (int)((e ? e : end) - t[3]);
  x->h = 1469598103934665603ull;
  for (int k = 0; k < x->nkind; k++) x->h = (x->h ^ (unsigned char)x->line[k]) * 1099511628211ull;
  for (int k = 0; k < x->npage; k++) x->h = (x->h ^ (unsigned char)x->page[k]) * 1099511628211ull;
  return x->npage ? 0 : -1;
}
static void fm_free(FmList *l) { free(l->v); free(l->text); memset(l, 0, sizeof *l); }
// (a list from a file: none, or not there, is an empty list. One that can't be read, or not whole, is not: -1. What's
//  missing from it would pass for removed there)
static int fm_read(const char *path, FmList *l) {
  struct stat st;
  FILE *f = path ? fopen(path, "rb") : NULL;
  if (!f) return path && stat(path, &st) == 0 ? -1 : 0;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  rewind(f);
  l->text = n >= 0 && n < 64L * 1024 * 1024 ? malloc((size_t)n + 1) : NULL;
  const int all = l->text && fread(l->text, 1, (size_t)n, f) == (size_t)n;
  fclose(f);
  if (!all) return -1;
  l->text[n] = 0;
  int lines = 1;
  for (const char *p = l->text; (p = strchr(p, '\n')); p++) lines++;
  l->v = malloc((size_t)lines * sizeof *l->v);
  if (!l->v) return -1;
  for (const char *p = l->text, *nl; p && *p; p = nl) {
    if ((nl = strchr(p, '\n'))) nl++;
    FmLine x = {.line = p, .n = (int)(nl ? nl - 1 - p : (long)strlen(p))};
    if (x.n && p[x.n - 1] == '\r') x.n--;
    if (fm_key(&x) == 0) l->v[l->n++] = x;
  }
  return 0;
}
static const FmLine *fm_has(const FmLine *v, int n, const FmLine *x) {
  for (int k = 0; k < n; k++)
    if (v[k].h == x->h && v[k].nkind == x->nkind && v[k].npage == x->npage && !memcmp(v[k].line, x->line, x->nkind) && !memcmp(v[k].page, x->page, x->npage)) return &v[k];
  return NULL;
}
// (this side's title only the beginning of theirs, cut to the room there is for it here (favs.c): theirs then)
static const FmLine *fm_whole(const FmLine *mine, const FmLine *theirs) {
  const char *a[2] = {mine->line, theirs->line};
  int n[2];
  for (int s = 0; s < 2; s++) { for (int k = 0; k < 2; k++) a[s] = strchr(a[s], '\t') + 1; n[s] = (int)(strchr(a[s], '\t') - a[s]); }
  return n[0] >= 180 && n[1] > n[0] && !memcmp(a[0], a[1], n[0]) ? theirs : mine;
}

int lv_favs_merge(const char *mine, const char *theirs, const char *base, const char *out, int *added, int *removed) {
  FmList m = {0}, t = {0}, b = {0};
  int r = -1, na = 0, nr = 0;
  if (fm_read(mine, &m) || fm_read(theirs, &t) || fm_read(base, &b)) goto done;
  char part[600];
  snprintf(part, sizeof part, "%s.part", out);
  FILE *f = fopen(part, "wb");
  if (!f) goto done;
  // their new ones (not in the base, not here), first
  for (int k = 0; k < t.n; k++) {
    if (fm_has(m.v, m.n, &t.v[k]) || fm_has(b.v, b.n, &t.v[k]) || fm_has(t.v, k, &t.v[k])) continue;
    fprintf(f, "%.*s\n", t.v[k].n, t.v[k].line); na++;
  }
  // then this side's: kept unless the other side removed it
  for (int k = 0; k < m.n; k++) {
    const FmLine *x = &m.v[k], *there = fm_has(t.v, t.n, x);
    if (fm_has(m.v, k, x)) continue;
    if (!there && fm_has(b.v, b.n, x)) { nr++; continue; }
    if (there) x = fm_whole(x, there);
    fprintf(f, "%.*s\n", x->n, x->line);
  }
  r = ferror(f) ? -1 : 0;
  if (fclose(f) != 0) r = -1;
  if (r == 0) { remove(out); r = rename(part, out) == 0 ? 0 : -1; }
  if (r != 0) remove(part);
done:
  fm_free(&m); fm_free(&t); fm_free(&b);
  if (added) *added = na;
  if (removed) *removed = nr;
  return r;
}
