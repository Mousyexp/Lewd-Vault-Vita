// See lists_card.h.
#include "lists_card.h"
#include "lvcrypt.h"
#include "smap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// (a renumbering that's being done: "new id\x01from\x01to\n" for each file, and "new id\x01\x01id\tuid\tnew uid\n" for each item. ".part": a
//  sync passes it over, here and on the PC)
#define NUMBERS "_app/numbers.part"

static const uint8_t *key_of(const LvCard *c) { return c->has_key ? c->key : NULL; }
static int hold(const LvCard *c, int on) { return c->host ? c->host->hold(c->host->u, on) : 0; }
static int step(const LvCard *c, int (*f)(void *a, LvVault *v), void *a) { return c->host ? c->host->step(c->host->u, f, a) : 1; }
static void news(const LvHost *h, int what, int i, const char *was) { if (h && h->news) h->news(h->u, what, i, was); }
static char *text_of(const char *root, const uint8_t *key, const char *name, int *lost) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", root, name);
  return (char *)lv_read_there(p, key, NULL, lost);
}
static int put_text(const LvCard *c, const char *name, const char *text) {
  char p[700];
  snprintf(p, sizeof p, "%s/_app", c->root);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s", c->root, name);
  return lv_write_all(p, key_of(c), text, strlen(text));
}
static int is_there(const char *root, const char *rel) {
  char p[1700];
  struct stat st;
  snprintf(p, sizeof p, "%s/%s", root, rel);
  return stat(p, &st) == 0;
}
static int move_file(const char *root, const char *from, const char *to) {
  char a[1700], b[1700];
  snprintf(a, sizeof a, "%s/%s", root, from);
  snprintf(b, sizeof b, "%s/%s", root, to);
  char *const sl = strrchr(b, '/');
  *sl = 0; mkdir(b, 0777); *sl = '/';
  return rename(a, b);
}
static int col_of(const LvCsv *c, const char *name) { for (int k = 0; c->nrows && k < c->ncells[0]; k++) if (!strcmp(c->rows[0][k], name)) return k; return -1; }
static const char *cell_of(const LvCsv *c, int r, int k) { return k >= 0 && k < c->ncells[r] ? c->rows[r][k] : ""; }

int lv_card_ours(const LvCard *c, char *text[LV_LISTS]) {
  int bad = 0;
  memset(text, 0, LV_LISTS * sizeof *text);
  if (c->host && c->host->flush(c->host->u) != 0) return -1;
  hold(c, 1);
  for (int k = 0, lost = 0; k < LV_LISTS && !bad; k++) { text[k] = text_of(c->root, key_of(c), LV_LIST[k], &lost); bad = lost; }
  hold(c, 0);
  for (int k = 0; bad && k < LV_LISTS; k++) { free(text[k]); text[k] = NULL; }
  return bad ? -1 : 0;
}
// (the next number raised to this one, if it isn't there yet. Held. other: whatever else is in state.json when there's none here)
static int next_up(const LvCard *c, long next, const char *other) {
  int lost;
  char *s = text_of(c->root, key_of(c), LV_LIST[LV_STATE], &lost);
  if (lost) return -1;
  int r = 0;
  if (next > lv_fold_next(s)) {
    char *t = lv_fold_with_next(s ? s : other, next);
    r = t ? put_text(c, LV_LIST[LV_STATE], t) : -1;
    free(t);
  }
  free(s);
  return r;
}
int lv_card_raise(const LvCard *c, long next) {
  hold(c, 1);
  const int r = next_up(c, next, NULL);
  hold(c, 0);
  return r;
}

// ---------- what's new from Drive ----------
typedef struct { LvTake t; const LvHost *h; LvIds ids; int stage, at, began, bad; unsigned char *have; } Taking;
static int taking(void *u, LvVault *v) {
  Taking *k = u;
  const LvTake *t = &k->t;
  k->began = 1;
  switch (k->stage) {
    case 0: // (columns this one hasn't had)
      if (t->to.nrows && lv_sync_columns(v, t->to.rows[0], t->to.ncells[0]) < 0) { k->bad = 1; return 1; }
      break;
    case 1: // (which of those that come are in it already)
      for (int n = 0, id = col_of(&t->to, "id"); n < 64 && k->at < t->nadd; n++, k->at++) k->have[k->at] = lv_ids_find(&k->ids, v, cell_of(&t->to, t->add[k->at], id)) >= 0;
      if (k->at < t->nadd) return 0;
      break;
    case 2:
      for (int n = 0; n < 16 && k->at < t->ncell; n++, k->at++) {
        const LvTakeCell *c = &t->cell[k->at];
        if (lv_sync_cell(v, lv_ids_find(&k->ids, v, c->id), c->col, c->was, c->now) < 0) { k->bad = 1; return 1; }
      }
      if (k->at < t->ncell) return 0;
      if (t->ncell) news(k->h, LV_CHANGED, -1, NULL);
      break;
    case 3: { // (gone there: out here all at once. Their files go with the others')
      unsigned char *drop = t->ngone ? calloc((size_t)v->n + 1, 1) : NULL;
      char *noted = NULL;
      int n = 0;
      if (t->ngone && !drop) { k->bad = 1; return 1; }
      for (int j = 0; j < t->ngone; j++) { const int i = lv_ids_find(&k->ids, v, t->gone[j]); if (i >= 0) drop[i] = 1, n++; }
      if (n && (n = lv_vault_remove(v, drop, NULL, &noted)) < 0) k->bad = 1;
      free(noted); // (both sides know of it)
      free(drop);
      if (k->bad) return 1;
      if (n) news(k->h, LV_SHRANK, -1, NULL);
      break;
    }
    case 4:
      if (lv_sync_uncount(v, t->uncount, t->nuncount) < 0) { k->bad = 1; return 1; }
      break;
    case 5: {
      const int before = v->n;
      if (k->at < t->nadd && k->h && !k->h->room(k->h->u, v->n + 32)) { k->bad = 1; return 1; }
      for (int n = 0; n < 32 && k->at < t->nadd; n++, k->at++) {
        const int r = t->add[k->at];
        if (!k->have[k->at] && lv_sync_item(v, t->to.rows[0], t->to.ncells[0], t->to.rows[r], t->to.ncells[r], t->path[k->at], t->bytes[k->at]) < 0) { k->bad = 1; break; }
      }
      if (v->n > before) news(k->h, LV_GREW, before, NULL);
      if (k->bad) return 1;
      if (k->at < t->nadd) return 0;
      break;
    }
    case 6:
      for (int n = 0; n < 16 && k->at < t->ncount; n++, k->at++) {
        const LvTakeCount *c = &t->count[k->at];
        const int i = lv_ids_find(&k->ids, v, c->id);
        if (i >= 0) lv_sync_count(v, i, c->views, c->last, c->likes, c->last_like, c->secs);
      }
      if (k->at < t->ncount) return 0;
      if (t->ncount) news(k->h, LV_CHANGED, -1, NULL);
      break;
    default: return 1;
  }
  k->stage++;
  k->at = 0;
  return 0;
}
static size_t bare(const char *s) { size_t n = strlen(s); while (n && (s[n - 1] == '\r' || s[n - 1] == '\n')) n--; return n; }
// (a log written anew, with what was put on its end since it was `was`. Held)
static int log_put(const LvCard *c, int k, const char *was, const char *now) {
  int lost;
  char *cur = text_of(c->root, key_of(c), LV_LIST[k], &lost);
  if (lost) return -1;
  const char *more = "";
  const size_t w = was ? bare(was) : 0;
  int r = -1;
  if (cur && was) more = strncmp(cur, was, w) ? NULL : cur + w;
  else if (cur && (more = strchr(cur, '\n'))) more -= more > cur && more[-1] == '\r'; // (it wasn't there: its heading, and what's under it)
  else if (cur) more = "";
  const size_t n = bare(now);
  char *t = more ? malloc(n + strlen(more) + 3) : NULL;
  if (t) {
    memcpy(t, now, n);
    strcpy(t + n, bare(more) ? more : "\r\n");
    r = put_text(c, LV_LIST[k], t);
    free(t);
  }
  free(cur);
  return r;
}
static int as_was(const LvCard *c, int k, const char *was) { // (1: the list on the card is still that. Held)
  int lost;
  char *cur = text_of(c->root, key_of(c), LV_LIST[k], &lost);
  const int same = !lost && (cur && was ? !strcmp(cur, was) : !cur && !was);
  free(cur);
  return same;
}
int lv_card_take(const LvCard *c, char *const ours[LV_LISTS], const LvFolded *to, LvWhere where, void *u) {
  Taking k = {.h = c->host};
  char *log = NULL;
  int r = -1, open = 0;
  if (lv_take_make(&k.t, ours[LV_INDEX], to->text[LV_INDEX], ours[LV_VIEWS], to->text[LV_VIEWS]) != 0) goto out;
  LvTake *const t = &k.t;
  if (!(k.have = calloc((size_t)t->nadd + 1, 1))) goto out;
  const int cat = col_of(&t->to, "category"), file = col_of(&t->to, "file"), uid = col_of(&t->to, "uid");
  for (int j = 0; j < t->nadd; j++) { // (some have their files here already: a sync that ended before the lists were done)
    char rel[900], dir[256];
    if (c->discreet) strcpy(dir, "Media"); else lv_safe_name(cell_of(&t->to, t->add[j], cat), dir, sizeof dir);
    snprintf(rel, sizeof rel, "%s/%s", dir, cell_of(&t->to, t->add[j], file));
    const char *at = where ? where(u, rel, cell_of(&t->to, t->add[j], uid), &t->bytes[j]) : NULL;
    if (!at) continue;
    const size_t n = strlen(c->root) + strlen(at) + 2;
    if (!(t->path[j] = malloc(n))) goto out;
    snprintf(t->path[j], n, "%s/%s", c->root, at);
  }
  // (our log says something of one that comes now: that goes first, or a sync cut short in between would leave it deleted)
  if (to->here[LV_DELETED] && ours[LV_DELETED] && lv_fold_undeleted(ours[LV_DELETED], to->text[LV_DELETED], &log) != 0) goto out;
  hold(c, 1);
  const int cleared = !log || log_put(c, LV_DELETED, ours[LV_DELETED], log) == 0;
  hold(c, 0);
  if (!cleared) goto out;
  const int lists = to->here[LV_INDEX] || to->here[LV_VIEWS];
  for (;;) {
    const int s = step(c, taking, &k);
    if (s < 0 || (s == 1 && k.began)) goto out; // (stopped, or closed in the middle of it: what's in is in, and the next sync finds out)
    if (s == 0) { if (k.bad) goto out; open = 1; break; }
    if (hold(c, 1) == 0) break; // (it isn't open, nor will it be while it's held: straight to the card)
    hold(c, 0);
  }
  if (open) {
    if (lists && c->host->flush(c->host->u) != 0) goto out;
    hold(c, 1);
  } else if (lists) {
    int ok = (!to->here[LV_INDEX] || as_was(c, LV_INDEX, ours[LV_INDEX])) && (!to->here[LV_VIEWS] || as_was(c, LV_VIEWS, ours[LV_VIEWS]));
    if (ok && to->here[LV_INDEX]) { lv_backup_today_root(c->root); ok = put_text(c, LV_LIST[LV_INDEX], to->text[LV_INDEX]) == 0; }
    if (!ok) { hold(c, 0); goto out; }
  }
  r = 0;
  if (to->here[LV_DELETED] && log_put(c, LV_DELETED, log ? log : ours[LV_DELETED], to->text[LV_DELETED]) != 0) r = -1;
  if (r == 0 && to->here[LV_EDITS] && log_put(c, LV_EDITS, ours[LV_EDITS], to->text[LV_EDITS]) != 0) r = -1;
  if (r == 0 && !open && to->here[LV_VIEWS] && put_text(c, LV_LIST[LV_VIEWS], to->text[LV_VIEWS]) != 0) r = -1;
  if (r == 0 && to->here[LV_STATE] && next_up(c, lv_fold_next(to->text[LV_STATE]), to->text[LV_STATE]) != 0) r = -1;
  hold(c, 0);
out:
  free(log); free(k.have);
  lv_ids_free(&k.ids);
  lv_take_free(&k.t);
  return r;
}

// ---------- new numbers ----------
typedef struct { const LvRenum *r; char id[40], *from, *to, *path; } One; // (from, to: its own file, NULL: it isn't here. path: as the vault has it then)
typedef struct { One *o; int n, at, bad, began; const LvHost *h; LvIds ids; } Numbering;
static int numbering(void *u, LvVault *v) {
  Numbering *k = u;
  int at[32], n = 0;
  k->began = 1;
  for (; n < 32 && k->at + n < k->n; n++) at[n] = lv_ids_find(&k->ids, v, k->o[k->at + n].id); // (all before the first changes)
  for (int j = 0; j < n; j++) {
    const One *o = &k->o[k->at + j];
    const LvRenum *r = o->r;
    if (at[j] < 0) continue; // (deleted meanwhile)
    if (lv_vault_renumber(v, at[j], &(LvNumber){r->nid, r->nuid, r->file, r->thumb, r->clip, r->stream}, o->path) != 0) { k->bad = 1; return 1; }
    news(k->h, LV_NUMBERED, at[j], o->id);
  }
  k->at += n;
  return k->at >= k->n;
}
// (all that are left have their new names taken by other files: one of those that isn't itself still to be renamed is an old
//  one's, of an item that's gone. It goes to the trash. 1: one has)
static int way_made(const char *root, const char *lines) {
  for (const char *p = lines, *e; (e = strchr(p, '\n')); p = e + 1) {
    const char *a = memchr(p, 1, (size_t)(e - p)), *b = a ? memchr(a + 1, 1, (size_t)(e - a - 1)) : NULL;
    char from[900], to[900], full[1700];
    if (!b || b == a + 1) continue;
    snprintf(from, sizeof from, "%.*s", (int)(b - a - 1), a + 1);
    snprintf(to, sizeof to, "%.*s", (int)(e - b - 1), b + 1);
    if (!strcmp(from, to) || !is_there(root, from) || !is_there(root, to)) continue;
    int waits = 0;
    for (const char *q = lines, *f; !waits && (f = strchr(q, '\n')); q = f + 1) {
      const char *c = memchr(q, 1, (size_t)(f - q)), *d = c ? memchr(c + 1, 1, (size_t)(f - c - 1)) : NULL;
      waits = d && (size_t)(d - c - 1) == strlen(to) && !strncasecmp(c + 1, to, strlen(to));
    }
    snprintf(full, sizeof full, "%s/%s", root, to);
    if (!waits && lv_trash(root, full, 0) == 0) return 1;
  }
  return 0;
}
// (the files' lines, "id\x01from\x01to\n": each from -> to, or back, as many times over as it takes: one's new name may be
//  another's old one. 0, or -1: not all of them)
static int files_moved(const char *root, char *lines, int back, const LvCsv *keep, void (*moved)(void *u, const char *from, const char *to), void *u) {
  int left = 1, some = 1;
  const int kid = keep ? col_of(keep, "id") : -1;
  while (left && some) {
    left = some = 0;
    for (char *p = lines, *e; (e = strchr(p, '\n')); p = e + 1) {
      char *a = memchr(p, 1, (size_t)(e - p)), *b = a ? memchr(a + 1, 1, (size_t)(e - a - 1)) : NULL;
      if (!b || b == a + 1) continue; // (an item, not a file)
      *a = *b = *e = 0;
      const char *from = back ? b + 1 : a + 1, *to = back ? a + 1 : b + 1;
      int its = 0;
      for (int r = 1; keep && r < keep->nrows && !its; r++) its = !strcmp(cell_of(keep, r, kid), p);
      if (!its && strcmp(from, to) && is_there(root, from)) {
        if (is_there(root, to)) left = 1;
        else if (move_file(root, from, to) == 0) { some = 1; if (moved) moved(u, from, to); }
        else left = 1;
      }
      *a = *b = 1; *e = '\n';
    }
    if (left && !some && !back) some = way_made(root, lines);
  }
  return left ? -1 : 0;
}
// (the counts are written after the index: cut off in between, they're still under the old numbers)
static int counts_moved(const char *root, const uint8_t *key, const char *lines, const LvCsv *ix) {
  int n = 0, all = 0, lost, bad = 0;
  char *text[LV_LISTS] = {0};
  LvCsv w = {0};
  SMap here = {0}, had = {0};
  for (const char *e = lines; (e = strchr(e, '\n')); e++) all++;
  LvRenum *m = calloc((size_t)all + 1, sizeof *m);
  text[LV_VIEWS] = text_of(root, key, LV_LIST[LV_VIEWS], &lost);
  if (!m || lost) { free(m); free(text[LV_VIEWS]); return -1; }
  lv_oom = 0;
  if (text[LV_VIEWS]) lv_csv_parse(text[LV_VIEWS], &w);
  bad |= lv_oom || smap_init(&here, ix->nrows, 0) != 0 || smap_init(&had, w.nrows, 0) != 0;
  lv_oom = 0;
  for (int r = 1, id = col_of(ix, "id"); r < ix->nrows && !bad; r++) bad |= smap_put(&here, cell_of(ix, r, id), r) != 0;
  for (int r = 1, id = col_of(&w, "id"); r < w.nrows && !bad; r++) bad |= smap_put(&had, cell_of(&w, r, id), r) != 0;
  for (const char *p = lines, *e; !bad && (e = strchr(p, '\n')); p = e + 1) {
    char l[128];
    snprintf(l, sizeof l, "%.*s", (int)(e - p), p);
    LvRenum *x = &m[n];
    memset(x, 0, sizeof *x);
    char *a = strstr(l, "\x01\x01");
    if (!a) continue;
    *a = 0;
    if (sscanf(a + 2, "%39[^\t]\t%23[^\t]\t%23[^\t]", x->id, x->uid, x->nuid) != 3) continue;
    snprintf(x->nid, sizeof x->nid, "%.39s", l);
    if (smap_get(&here, x->nid) >= 0 && smap_get(&had, x->nid) < 0 && smap_get(&had, x->id) >= 0) n++;
  }
  if (n && !bad) {
    char p[700];
    snprintf(p, sizeof p, "%s/%s", root, LV_LIST[LV_VIEWS]);
    bad |= lv_fold_renumber(text, m, n) != 0 || lv_write_all(p, key, text[LV_VIEWS], strlen(text[LV_VIEWS])) != 0;
  }
  smap_free(&here); smap_free(&had);
  lv_csv_free(&w);
  for (int k = 0; k < LV_LISTS; k++) free(text[k]);
  free(m);
  return bad ? -1 : 0;
}
int lv_card_mend(const char *root, const uint8_t *key) {
  int lost;
  char *t = text_of(root, key, NUMBERS, &lost);
  if (lost) return -1;
  if (!t) return 0;
  for (int j = 0; j < LV_LISTS; j++) { char p[700]; snprintf(p, sizeof p, "%s/%s", root, LV_LIST[j]); lv_write_mend(p); } // (it may have been one of these that was being written)
  char *index = text_of(root, key, LV_LIST[LV_INDEX], &lost);
  int r = -1;
  if (!lost) {
    LvCsv c = {0};
    lv_oom = 0;
    if (index) lv_csv_take(index, &c);
    r = lv_oom ? -1 : files_moved(root, t, 1, &c, NULL, NULL) | counts_moved(root, key, t, &c);
    lv_oom = 0;
    lv_csv_free(&c);
    char p[700];
    snprintf(p, sizeof p, "%s/" NUMBERS, root);
    if (r == 0) remove(p);
  }
  free(t);
  return r;
}
static int line_add(char **t, size_t *n, const char *id, const char *from, size_t fn, const char *to, size_t tn) {
  const size_t l = strlen(id), more = l + fn + tn + 3;
  char *s = realloc(*t, *n + more + 1);
  if (!s) return -1;
  *t = s;
  s += *n;
  *n += more;
  memcpy(s, id, l); s += l; *s++ = 1;
  memcpy(s, from, fn); s += fn; *s++ = 1;
  memcpy(s, to, tn); s += tn; *s++ = '\n'; *s = 0;
  return 0;
}
int lv_card_renumber(const LvCard *c, const LvRenum *rn, int n, LvWhere where, void (*moved)(void *u, const char *from, const char *to), void *u) {
  Numbering k = {.h = c->host};
  char *text[LV_LISTS] = {0}, *lines = NULL;
  LvRenum *now = NULL;
  LvCsv ix = {0};
  SMap by = {0};
  size_t nl = 0;
  int r = -1, held = 1, moving = 0;
  const int open = hold(c, 1);
  for (int j = 0, lost = 0; j < LV_LISTS; j++) { if (j == LV_DELETED) continue; text[j] = text_of(c->root, key_of(c), LV_LIST[j], &lost); if (lost) goto out; }
  if (!text[LV_INDEX]) goto out;
  lv_oom = 0;
  lv_csv_parse(text[LV_INDEX], &ix);
  if (lv_oom) { lv_oom = 0; goto out; }
  k.o = calloc((size_t)n + 1, sizeof *k.o);
  now = calloc((size_t)n + 1, sizeof *now);
  if (!k.o || !now || smap_init(&by, ix.nrows, 0) != 0) goto out;
  const int id = col_of(&ix, "id"), cat = col_of(&ix, "category"), file = col_of(&ix, "file");
  for (int j = 1; j < ix.nrows; j++) if (smap_put(&by, cell_of(&ix, j, id), j) != 0) goto out;
  long next = lv_fold_next(text[LV_STATE]);
  for (int j = 0; j < n; j++) { // (those that are as they were)
    const int row = smap_get(&by, rn[j].id);
    const char *mv = rn[j].moves ? rn[j].moves : "";
    if (row < 0) continue;
    One *o = &k.o[k.n];
    if (rn[j].file) {
      char rel[900], dir[256];
      if (c->discreet) strcpy(dir, "Media"); else lv_safe_name(cell_of(&ix, row, cat), dir, sizeof dir);
      snprintf(rel, sizeof rel, "%s/%s", dir, cell_of(&ix, row, file));
      const char *a = strchr(mv, 1), *e = strchr(mv, '\n');
      if (!a || !e || a > e || strlen(rel) != (size_t)(a - mv) || strncmp(mv, rel, strlen(rel))) continue;
      const char *at = where(u, rel, rn[j].uid, NULL), *to = a + 1;
      if (at) { // (it may be in another folder than its category's: it stays there. Not one that has its new name in Drive already)
        const char *name = memrchr(to, '/', (size_t)(e - to)), *sl = strrchr(at, '/');
        const size_t dn = sl && name && !rn[j].twin && strcmp(at, rel) ? (size_t)(sl - at) : 0, tn = dn ? dn + (size_t)(e - name) : (size_t)(e - to);
        o->from = strdup(at);
        if ((o->to = malloc(tn + 1))) { if (dn) { memcpy(o->to, at, dn); memcpy(o->to + dn, name, (size_t)(e - name)); } else memcpy(o->to, to, tn); o->to[tn] = 0; }
        o->path = malloc(strlen(c->root) + tn + 2);
        if (!o->from || !o->to || !o->path) { k.n++; goto out; }
        sprintf(o->path, "%s/%s", c->root, o->to);
      }
      mv = e + 1;
    }
    const long no = strtol(rn[j].nuid, NULL, 10);
    if (!rn[j].twin) { // (something was saved under it meanwhile: it's asked again)
      if (no < next) { free(o->from); free(o->to); free(o->path); memset(o, 0, sizeof *o); continue; }
      next = no + 1;
    }
    o->r = &rn[j];
    snprintf(o->id, sizeof o->id, "%s", rn[j].id);
    now[k.n++] = rn[j];
    char its[100];
    const int in = snprintf(its, sizeof its, "%s\t%s\t%s", rn[j].id, rn[j].uid, rn[j].nuid);
    if (line_add(&lines, &nl, rn[j].nid, "", 0, its, (size_t)in) != 0) goto out;
    if (o->from && line_add(&lines, &nl, rn[j].nid, o->from, strlen(o->from), o->to, strlen(o->to)) != 0) goto out;
    for (const char *a, *e; (a = strchr(mv, 1)) && (e = strchr(a, '\n')); mv = e + 1)
      if (line_add(&lines, &nl, rn[j].nid, mv, (size_t)(a - mv), a + 1, (size_t)(e - a - 1)) != 0) goto out;
  }
  if (!k.n) { r = 0; goto out; }
  // (the numbers are taken; then it's noted; then the files, the edits' log, the vault)
  if (next_up(c, next, NULL) != 0 || (lines && put_text(c, NUMBERS, lines) != 0)) goto out;
  moving = 1;
  if (lines && files_moved(c->root, lines, 0, NULL, moved, u) != 0) goto out;
  if (lv_fold_renumber(text, now, k.n) != 0) goto out;
  if (text[LV_EDITS] && put_text(c, LV_LIST[LV_EDITS], text[LV_EDITS]) != 0) goto out;
  if (open) {
    if (step(c, numbering, &k) != 0 || k.bad) goto out;
    moving = 0;
    hold(c, 0);
    held = 0;
    r = c->host->flush(c->host->u);
  } else r = put_text(c, LV_LIST[LV_INDEX], text[LV_INDEX]) != 0 || (text[LV_VIEWS] && put_text(c, LV_LIST[LV_VIEWS], text[LV_VIEWS]) != 0) ? -1 : 0;
  if (r == 0) {
    char p[700];
    snprintf(p, sizeof p, "%s/" NUMBERS, c->root);
    remove(p);
  }
  moving = 0;
out:
  if (moving && lines && !k.began && files_moved(c->root, lines, 1, NULL, moved, u) == 0) { // (all as it was)
    char p[700];
    snprintf(p, sizeof p, "%s/" NUMBERS, c->root);
    remove(p);
  }
  if (held) hold(c, 0);
  for (int j = 0; k.o && j < n; j++) { free(k.o[j].from); free(k.o[j].to); free(k.o[j].path); }
  for (int j = 0; j < LV_LISTS; j++) free(text[j]);
  free(k.o); free(now); free(lines);
  smap_free(&by);
  lv_csv_free(&ix);
  lv_ids_free(&k.ids);
  return r;
}

// ---------- files that came ----------
typedef struct { const LvCard *c; char *const *rel; const long long *bytes; int n, bad; } Came;
static int came(void *u, LvVault *v) {
  Came *k = u;
  SMap m = {0};
  char (*no)[24] = calloc((size_t)k->n + 1, sizeof *no);
  int any = 0;
  if (!no || smap_init(&m, k->n, 0) != 0) { free(no); k->bad = 1; return 1; }
  for (int j = 0; j < k->n; j++) { // (000123_..., 000123.jpg: by its number. A pack of thumbnails is of many)
    const char *name = strrchr(k->rel[j], '/');
    name = name ? name + 1 : k->rel[j];
    const size_t d = strspn(name, "0123456789");
    if (d < 1 || d > 20 || (name[d] != '_' && name[d] != '.')) { any |= !strncmp(k->rel[j], "_app/thumbs/", 12); continue; }
    memcpy(no[j], name, d);
    smap_put(&m, no[j], j);
  }
  for (int i = 0; i < v->n; i++) {
    const int j = smap_get(&m, v->items[i].uid);
    if (j < 0) continue;
    for (int q = 0; q < k->n; q++) { // (its own file, and any others of it)
      if (q != j && strcmp(no[q], no[j])) continue;
      if (strncmp(k->rel[q], "_app/", 5)) {
        char p[1700];
        snprintf(p, sizeof p, "%s/%s", k->c->root, k->rel[q]);
        if (lv_sync_path(v, i, p, k->bytes[q]) != 0) k->bad = 1;
      }
    }
    news(k->c->host, LV_CAME, i, NULL);
  }
  if (any) news(k->c->host, LV_CAME, -1, NULL);
  smap_free(&m);
  free(no);
  return 1;
}
int lv_card_came(const LvCard *c, char *const *rel, const long long *bytes, int n) {
  Came k = {c, rel, bytes, n, 0};
  return n && step(c, came, &k) == 0 && k.bad ? -1 : 0;
}
