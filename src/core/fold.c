// Two devices' lists of one vault made one: see fold.h.
#include "fold.h"
#include "smap.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char *const LV_LIST[LV_LISTS] = {"index.csv", "views.csv", "_app/deleted.csv", "_app/edits.csv", "_app/state.json"};

enum { ID, UID, FILE_, NAME, CATEGORY, KIND, NSFW, QUALITY, ADDED, WIDTH, HEIGHT, DURATION, PREVIEW, THUMB, HASH, STREAM, TSIZE, COLLECTION, COVER, TAGS, SOURCE, COLS };
static const char *const COL[COLS] = {"id", "uid", "file", "original_name", "category", "kind", "nsfw", "quality", "added", "width", "height", "duration",
                                      "preview_id", "thumb", "thumbhash", "stream_id", "thumb_size", "collection", "collection_cover", "tags", "source"};
static int by_hand(int c) { return c == CATEGORY || c == NSFW || c == QUALITY || c == COLLECTION || c == COVER || c == TAGS || c == NAME; }

// ---------- a list, read ----------
typedef struct { LvCsv c; int at[COLS], nh; SMap ids; } Sheet; // (at: where each column is, -1: it has none; ids: an item's first row)
static int col_of(char **h, int n, const char *name) { for (int k = 0; k < n; k++) if (!strcmp(h[k], name)) return k; return -1; }
static const char *cell(const LvCsv *c, int r, int k) { return r >= 0 && k >= 0 && k < c->ncells[r] ? c->rows[r][k] : ""; }
static const char *get(const Sheet *s, int r, int c) { return cell(&s->c, r, s->at[c]); }
static int row_of(const Sheet *s, const char *id) { return smap_get(&s->ids, id); }
// (0; -1 no memory; -2 it isn't one)
static int parse(LvCsv *c, const char *text) {
  memset(c, 0, sizeof *c);
  if (!text || !*text) return 0;
  lv_oom = 0;
  lv_csv_parse(text, c);
  const int r = lv_oom ? -1 : 0;
  lv_oom = 0;
  return r;
}
static int sheet_read(Sheet *s, const char *text) {
  memset(s, 0, sizeof *s);
  for (int k = 0; k < COLS; k++) s->at[k] = -1;
  if (parse(&s->c, text) != 0) return -1;
  if (!s->c.nrows) return 0;
  s->nh = s->c.ncells[0];
  for (int k = 0; k < COLS; k++) s->at[k] = col_of(s->c.rows[0], s->nh, COL[k]);
  if (s->at[ID] < 0) return -2;
  if (smap_init(&s->ids, s->c.nrows, 0) != 0) return -1;
  for (int r = 1; r < s->c.nrows; r++) if (*get(s, r, ID)) smap_put(&s->ids, get(s, r, ID), r);
  return 0;
}
static void sheet_free(Sheet *s) { lv_csv_free(&s->c); smap_free(&s->ids); }

// ---------- the sync logs, both sides' ----------
#define KEEP_DAYS 365
static int64_t ms_of(const char *t) { return lv_time_key(t, 17); }
typedef struct { LvCsv c; int id, uid, at, col, val, edits; SMap ids; int *next; } Log; // (ids: an id's latest row; next: another row with the same id)
static int log_read(Log *l, const char *text, int edits) {
  memset(l, 0, sizeof *l);
  l->id = l->uid = l->at = l->col = l->val = -1;
  l->edits = edits;
  if (parse(&l->c, text) != 0) return -1;
  if (!l->c.nrows) return 0;
  char **h = l->c.rows[0];
  const int n = l->c.ncells[0];
  l->id = col_of(h, n, "id"); l->uid = col_of(h, n, "uid"); l->at = col_of(h, n, edits ? "at" : "deleted_at");
  l->col = col_of(h, n, "column"); l->val = col_of(h, n, "value");
  if (l->id < 0 || (edits && (l->col < 0 || l->val < 0))) return -2;
  if (smap_init(&l->ids, l->c.nrows, 0) != 0 || !(l->next = malloc((size_t)l->c.nrows * sizeof *l->next))) return -1;
  for (int r = 1; r < l->c.nrows; r++) {
    const char *id = cell(&l->c, r, l->id);
    l->next[r] = -1;
    if (!*id) continue;
    const int k = smap_get(&l->ids, id);
    if (k < 0) smap_put(&l->ids, id, r);
    else if (edits) { l->next[r] = l->next[k]; l->next[k] = r; } // (all of them: gone through)
    else if (strcmp(cell(&l->c, r, l->at), cell(&l->c, k, l->at)) > 0) smap_set(&l->ids, id, r);
  }
  return 0;
}
static void log_free(Log *l) { lv_csv_free(&l->c); smap_free(&l->ids); free(l->next); }
static int64_t cutoff(void) {
  const time_t t = time(NULL) - (time_t)KEEP_DAYS * 86400;
  struct tm g;
  char s[32];
  gmtime_r(&t, &g);
  strftime(s, sizeof s, "%Y%m%d%H%M%S", &g);
  return ms_of(s);
}
// (its row in this log, -1: none that counts. One that came to the vault over a day after that is another item: the
//  clocks of two devices are never that far apart. Whole days, as yyyymmdd: a month's end counts as more, which is as well)
static int deleted_in(const Log *l, const char *id, const char *added, int64_t old) {
  const int r = smap_get(&l->ids, id);
  if (r < 0) return -1;
  const char *at = cell(&l->c, r, l->at);
  if (!*at) return r;
  if (ms_of(at) < old || (*added && ms_of(added) / 1000000000 > ms_of(at) / 1000000000 + 1)) return -1;
  return r;
}
static int edit_in(const Log *l, const char *id, const char *column) { // (the row of the latest value given to it, or -1)
  int best = -1;
  for (int r = smap_get(&l->ids, id); r >= 0; r = l->next[r]) {
    if (strcmp(cell(&l->c, r, l->col), column)) continue;
    const int c = best < 0 ? 1 : strcmp(cell(&l->c, r, l->at), cell(&l->c, best, l->at));
    if (c > 0 || (c == 0 && r > best)) best = r;
  }
  return best;
}

static int has_edit(const Log *l, const char *id, const char *column, const char *value, const char *at) { // (at NULL: whenever)
  for (int r = smap_get(&l->ids, id); r >= 0; r = l->next[r])
    if (!strcmp(cell(&l->c, r, l->col), column) && !strcmp(cell(&l->c, r, l->val), value) && (!at || !strcmp(cell(&l->c, r, l->at), at))) return 1;
  return 0;
}
static int new_edit(const Log *a, const Log *b, const char *id, const char *column, const char *value) { // (one in b that a doesn't know of, to this value)
  for (int r = smap_get(&b->ids, id); r >= 0; r = b->next[r])
    if (!strcmp(cell(&b->c, r, b->col), column) && !strcmp(cell(&b->c, r, b->val), value) && !has_edit(a, id, column, value, cell(&b->c, r, b->at))) return 1;
  return 0;
}

// ---------- which files belong to an item ----------
static void media_of(const char *category, const char *file, int discreet, char *out, size_t cap) {
  char d[256];
  if (discreet) snprintf(d, sizeof d, "Media"); else lv_safe_name(category, d, sizeof d);
  snprintf(out, cap, "%s/%s", d, file);
}
// (what a cell naming a helper, a file in _app, stands for, as a path in the vault: 0 it's none. slice: of a pack, whose path it is then)
static int helper_of(int c, const char *v, const char *uid, char *out, size_t cap, int *slice) {
  static const char *const folder[4] = {"thumbs", "clips", "streams", "audio"};
  *slice = 0;
  if (!*v) return 0;
  char id[600];
  size_t n = strlen(v);
  const char *c2 = strrchr(v, ':');
  if (c2 && c2 > v) for (const char *p = c2 - 1; p > v; p--) if (*p == ':') { n = (size_t)(p - v); *slice = 1; break; }
  if (n >= sizeof id) return 0;
  memcpy(id, v, n);
  id[n] = 0;
  for (int k = 0; k < 4; k++) {
    const size_t l = strlen(folder[k]);
    char name[512];
    if (strncmp(id, folder[k], l) || id[l] != '-') continue;
    if (lv_b64url_decode(id + l + 1, name, sizeof name) <= 0 || strstr(name, "..")) return 0;
    // (some have their folder in the name already)
    if (!strncmp(name, "_app/", 5)) snprintf(out, cap, "%s", name);
    else if (strchr(name, '/')) return 0;
    else snprintf(out, cap, "_app/%s/%s", folder[k], name);
    return 1;
  }
  if (!*uid) return 0;
  if (c == THUMB) snprintf(out, cap, "_app/thumbs/%s.webp", uid);
  else if (c == PREVIEW) snprintf(out, cap, "_app/clips/%s.mp4", uid);
  else return 0;
  return 1;
}
static const int HELPERS[3] = {THUMB, PREVIEW, STREAM};

// ---------- putting them together ----------
typedef struct { char **h; int n, *a, *b, *w, own, is_a, is_b; } Heads; // (the columns of both; a, b, w: where each is in ours, theirs and the one before. is_a: just ours, in ours' order)
typedef struct {
  const LvFoldIn *in;
  Sheet a, b, w; // (ours, theirs, as both were)
  Log da, db, dw, ea, eb; // (deletions: ours, theirs, those both knew; edits)
  int64_t old;
  int kin, oom;
  unsigned char *taken; // (theirs' rows that are one of ours under another number)
  char **made; int nmade, cmade;
  char ***rows; int *nc, n, room;
  char ***own; int nown, cown;
  SMap alive;
  Heads H;
} Fold;

static const char *keep(Fold *f, char *s) { // (s is the fold's from here on)
  if (!s) { f->oom = 1; return ""; }
  if (f->nmade == f->cmade) {
    const int c = f->cmade ? f->cmade * 2 : 64;
    char **m = realloc(f->made, (size_t)c * sizeof *m);
    if (!m) { free(s); f->oom = 1; return ""; }
    f->made = m; f->cmade = c;
  }
  return f->made[f->nmade++] = s;
}
static char **new_row(Fold *f, int n) {
  char **r = malloc((size_t)(n + 1) * sizeof *r);
  if (r && f->nown == f->cown) {
    const int c = f->cown ? f->cown * 2 : 64;
    char ***m = realloc(f->own, (size_t)c * sizeof *m);
    if (m) { f->own = m; f->cown = c; } else { free(r); r = NULL; }
  }
  if (!r) { f->oom = 1; return NULL; }
  return f->own[f->nown++] = r;
}
static void put_row(Fold *f, char **row, int n) {
  if (f->n == f->room) {
    const int c = f->room ? f->room * 2 : 256;
    char ***r = realloc(f->rows, (size_t)c * sizeof *r);
    if (r) f->rows = r;
    int *k = r ? realloc(f->nc, (size_t)c * sizeof *k) : NULL;
    if (k) f->nc = k;
    if (!k) { f->oom = 1; return; }
    f->room = c;
  }
  if (!row) return;
  f->rows[f->n] = row; f->nc[f->n++] = n;
}
static void list_begin(Fold *f) { f->n = 0; }
static void heads_free(Heads *H) { if (H->own) free(H->h); free(H->a); free(H->b); free(H->w); memset(H, 0, sizeof *H); }
static int heads(Heads *H, const LvCsv *a, const LvCsv *b, const LvCsv *w) {
  memset(H, 0, sizeof *H);
  char **ha = a->nrows ? a->rows[0] : NULL, **hb = b->nrows ? b->rows[0] : NULL;
  const int na = ha ? a->ncells[0] : 0, nb = hb ? b->ncells[0] : 0;
  int only_a = 0, only_b = 0;
  for (int k = 0; k < na; k++) only_a += col_of(hb, nb, ha[k]) < 0;
  for (int k = 0; k < nb; k++) only_b += col_of(ha, na, hb[k]) < 0;
  if (ha && !only_b) { H->h = ha; H->n = na; }
  else if (hb && !only_a) { H->h = hb; H->n = nb; }
  else {
    H->own = 1;
    if (!(H->h = malloc((size_t)(na + nb + 1) * sizeof *H->h))) return -1;
    for (int k = 0; k < na; k++) H->h[H->n++] = ha[k];
    for (int k = 0; k < nb; k++) if (col_of(ha, na, hb[k]) < 0) H->h[H->n++] = hb[k];
  }
  H->a = malloc((size_t)(H->n + 1) * sizeof(int)); H->b = malloc((size_t)(H->n + 1) * sizeof(int)); H->w = malloc((size_t)(H->n + 1) * sizeof(int));
  if (!H->a || !H->b || !H->w) return -1;
  H->is_a = na == H->n; H->is_b = nb == H->n;
  for (int k = 0; k < H->n; k++) {
    H->a[k] = col_of(ha, na, H->h[k]); H->b[k] = col_of(hb, nb, H->h[k]);
    H->w[k] = w && w->nrows ? col_of(w->rows[0], w->ncells[0], H->h[k]) : -1;
    H->is_a &= H->a[k] == k; H->is_b &= H->b[k] == k;
  }
  return 0;
}
// (a row of ours (map a) or theirs (map b) in the columns of both)
static void put_as(Fold *f, const LvCsv *c, int r, const int *map, int as_is) {
  if (as_is) { put_row(f, c->rows[r], c->ncells[r]); return; }
  char **row = new_row(f, f->H.n);
  if (!row) return;
  for (int k = 0; k < f->H.n; k++) row[k] = (char *)cell(c, r, map[k]);
  put_row(f, row, f->H.n);
}
static char *text_of(Fold *f) {
  if (f->oom) return NULL;
  lv_oom = 0;
  char *t = lv_csv_text(f->rows, f->nc, f->n);
  if (!t || lv_oom) f->oom = 1;
  lv_oom = 0;
  return t;
}
static char *again(Fold *f, const char *t) { char *s = strdup(t); if (!s) f->oom = 1; return s; }

static int digits_in(const char *t) { int n = 0; for (; *t; t++) n += *t >= '0' && *t <= '9'; return n; }
static int same_moment(const char *p, const char *t) { // (to the thousandth, if both tell it: two devices save things in one second)
  const int d = digits_in(p) >= 17 && digits_in(t) >= 17 ? 17 : 14;
  return !*p || !*t || lv_time_key(p, d) == lv_time_key(t, d);
}
static int same_item(const Sheet *x, int r, const Sheet *y, int q) { return same_moment(get(x, r, ADDED), get(y, q, ADDED)); } // (of one number)
static int bits_of(const Fold *f, const Sheet *s, int r, int anywhere) {
  char p[1200];
  if (!f->in->file) return 0;
  media_of(get(s, r, CATEGORY), get(s, r, FILE_), f->in->discreet, p, sizeof p);
  return f->in->file(f->in->u, p, anywhere && *get(s, r, UID) ? get(s, r, UID) : NULL);
}
// Whether a deletion in the other side's log is about this item, or about another one that had its number: it is when the
// item was on both sides. Never synced before, two vaults that have the same items are copies of one another
static int about(const Fold *f, const Sheet *s, int r) {
  const char *id = get(s, r, ID);
  const int rw = row_of(&f->w, id);
  if (rw >= 0 && same_item(s, r, &f->w, rw)) return 1;
  if (s == &f->b && smap_get(&f->dw.ids, id) >= 0) return 1; // (both knew of it then: theirs is an older list, put over a newer one)
  // (one of ours without its file: it came with a list from there, by a sync that ended before its file was here)
  if (s == &f->a && f->in->file && row_of(&f->b, id) < 0 && !(bits_of(f, s, r, 1) & FOLD_HERE)) return 1;
  if (f->w.c.nrows) return 0; // (it's known what both had, and this wasn't there)
  const int bits = bits_of(f, s, r, 0);
  // (its category was changed: its file lies in the old one's folder still, and both had it there)
  if (s == &f->a && (bits_of(f, s, r, 1) & (FOLD_HERE | FOLD_STEP | FOLD_OTHER)) == (FOLD_HERE | FOLD_STEP)) return 1;
  // (deleted here, its file's gone from here as well: one that's here came by a sync that ended before the lists were)
  if (bits & FOLD_STEP) return s == &f->a || !(bits & FOLD_HERE);
  return f->in->synced ? 0 : f->kin;
}

// (our item r is in the logs' deletions. One in our own log whose file's here was brought back since, or never was
//  taken away: it's only gone if it was deleted there after that)
static int logged_gone(const Fold *f, int r) {
  const char *id = get(&f->a, r, ID), *added = get(&f->a, r, ADDED);
  const int o = deleted_in(&f->da, id, added, f->old), t = deleted_in(&f->db, id, added, f->old);
  if (o < 0 || !(bits_of(f, &f->a, r, 1) & FOLD_HERE)) return o >= 0 || t >= 0;
  return t >= 0 && strcmp(cell(&f->db.c, t, f->db.at), cell(&f->da.c, o, f->da.at)) > 0;
}

// ---------- two items with one number ----------
static long number_of(const char *uid) { return *uid >= '0' && *uid <= '9' ? strtol(uid, NULL, 10) : 0; }
static long next_of(const char *state) {
  const char *k = state ? strstr(state, "\"nextUid\"") : NULL;
  k = k ? strchr(k, ':') : NULL;
  return k ? strtol(k + 1, NULL, 10) : 0;
}
static long top_in(const Sheet *s, long top) {
  for (int r = 1; r < s->c.nrows; r++) { const long u = number_of(get(s, r, UID)); if (u > top) top = u; }
  return top;
}
static long top_gone(const Log *l, long top) {
  for (int r = 1; r < l->c.nrows; r++) { const long u = number_of(cell(&l->c, r, l->uid)); if (u > top) top = u; }
  return top;
}
static long top_of(const Fold *f) {
  long top = top_gone(&f->da, top_gone(&f->db, top_in(&f->a, top_in(&f->b, top_in(&f->w, f->in->top)))));
  const long n[2] = {next_of(f->in->ours[LV_STATE]), next_of(f->in->theirs[LV_STATE])};
  for (int k = 0; k < 2; k++) if (n[k] - 1 > top) top = n[k] - 1;
  return top;
}
// (theirs' row of our item r under another number: the PC gives it one when it finds two with the same)
static int twin_of(const Fold *f, int r) {
  const char *ad = get(&f->a, r, ADDED);
  if (!*ad) return -1;
  for (int q = 1; q < f->b.c.nrows; q++) {
    const char *id = get(&f->b, q, ID), *at = get(&f->b, q, ADDED);
    if (!*id || f->taken[q] || !*get(&f->b, q, UID) || !*at || !same_moment(ad, at)) continue;
    if (strcmp(get(&f->b, q, KIND), get(&f->a, r, KIND)) || strcmp(get(&f->b, q, NAME), get(&f->a, r, NAME))) continue;
    const int o = row_of(&f->a, id);
    if (o < 0 || !same_item(&f->a, o, &f->b, q)) return q; // (one of ours has that number, and is to have another itself)
  }
  return -1;
}
static char *renamed(const char *name, const char *uid, const char *nuid) { // ("000123_x.webp" with its new number; NULL: its name isn't its number's)
  const size_t n = strlen(uid), l = strlen(name) + strlen(nuid) + 1;
  if (!n || strncmp(name, uid, n) || (name[n] >= '0' && name[n] <= '9') || (name[n] >= 'A' && name[n] <= 'Z') || (name[n] >= 'a' && name[n] <= 'z')) return NULL;
  char *s = malloc(l);
  if (s) snprintf(s, l, "%s%s", nuid, name + n);
  return s;
}
static void more(char **s, const char *a, const char *b, int *oom) { // ("a\x01b\n" on its end)
  const size_t n = *s ? strlen(*s) : 0, l = n + strlen(a) + strlen(b) + 3;
  char *t = realloc(*s, l);
  if (!t) { *oom = 1; return; }
  snprintf(t + n, l - n, "%s\x01%s\n", a, b);
  *s = t;
}
static int clash(Fold *f, LvFolded *out, int r, int q, long next) { // (our item r: number next, or that of theirs' row q)
  LvRenum *m = realloc(out->num, (size_t)(out->nnum + 1) * sizeof *m);
  if (!m) return f->oom = 1, -1;
  out->num = m;
  m += out->nnum++;
  memset(m, 0, sizeof *m);
  const char *uid = get(&f->a, r, UID), *cat = get(&f->a, r, CATEGORY), *file = get(&f->a, r, FILE_);
  snprintf(m->id, sizeof m->id, "%s", get(&f->a, r, ID));
  snprintf(m->uid, sizeof m->uid, "%s", uid);
  m->twin = q >= 0;
  if (q >= 0) { snprintf(m->nid, sizeof m->nid, "%s", get(&f->b, q, ID)); snprintf(m->nuid, sizeof m->nuid, "%s", get(&f->b, q, UID)); }
  else { snprintf(m->nuid, sizeof m->nuid, "%06ld", next); snprintf(m->nid, sizeof m->nid, "item-%s", m->nuid); }
  char from[1200], to[1200];
  int cut = 0, slice;
  if (q >= 0) m->file = again(f, get(&f->b, q, FILE_));
  else m->file = renamed(file, uid, m->nuid);
  if (m->file && *file) {
    media_of(cat, file, f->in->discreet, from, sizeof from);
    media_of(q >= 0 ? get(&f->b, q, CATEGORY) : cat, m->file, f->in->discreet, to, sizeof to);
    if (strcmp(from, to)) more(&m->moves, from, to, &cut);
  }
  char **const now[3] = {&m->thumb, &m->clip, &m->stream};
  for (int k = 0; k < 3; k++) {
    const int c = HELPERS[k];
    const char *v = get(&f->a, r, c), *t = q >= 0 ? get(&f->b, q, c) : "";
    if (!*v || !helper_of(c, v, uid, from, sizeof from, &slice) || slice) { if (*t) *now[k] = again(f, t); continue; }
    if (q >= 0) {
      if (*t) *now[k] = again(f, t);
      if (*t && helper_of(c, t, m->nuid, to, sizeof to, &slice) && !slice && strcmp(from, to)) more(&m->moves, from, to, &cut);
      continue;
    }
    char *name = strrchr(from, '/') + 1, *nn = renamed(name, uid, m->nuid);
    if (!nn) continue; // (a name of its own: it stays)
    snprintf(to, sizeof to, "%.*s%s", (int)(name - from), from, nn);
    more(&m->moves, from, to, &cut);
    const char *dash = strchr(v, '-');
    if (dash && (!strncmp(v, "thumbs-", 7) || !strncmp(v, "clips-", 6) || !strncmp(v, "streams-", 8) || !strncmp(v, "audio-", 6))) {
      char b[900], id[1000];
      lv_b64url_encode(nn, b, sizeof b);
      snprintf(id, sizeof id, "%.*s%s", (int)(dash + 1 - v), v, b);
      *now[k] = again(f, id);
    } else *now[k] = renamed(v, uid, m->nuid);
    free(nn);
  }
  if (cut) f->oom = 1;
  return 0;
}
// (another device has given its number to something whose files are in Drive already, its row in the list isn't yet)
static int number_taken(const Fold *f, int r) {
  if (!f->in->file) return 0;
  if (bits_of(f, &f->a, r, 1) & FOLD_OTHER) return 1;
  for (int k = 0; k < 3; k++) {
    char p[700];
    int slice;
    if (helper_of(HELPERS[k], get(&f->a, r, HELPERS[k]), get(&f->a, r, UID), p, sizeof p, &slice) && !slice && (f->in->file(f->in->u, p, NULL) & FOLD_OTHER)) return 1;
  }
  return 0;
}
// (below Drive's next number, and it isn't one that was taken there for ours: another device has it, or will have)
static int number_theirs(const Fold *f, int r) {
  const long n = number_of(get(&f->a, r, UID));
  if (n <= 0 || n >= next_of(f->in->theirs[LV_STATE])) return 0;
  for (int k = 0; k < f->in->nmine; k++) if (n >= f->in->mine[k][0] && n < f->in->mine[k][1]) return 0;
  return 1;
}
static int clashes(Fold *f, LvFolded *out) {
  long next = 0;
  for (int r = 1; r < f->a.c.nrows && !f->oom; r++) {
    const char *id = get(&f->a, r, ID);
    if (!*id || row_of(&f->a, id) != r) continue;
    const int rb = row_of(&f->b, id);
    int twin = -1;
    if (rb >= 0) {
      if (same_item(&f->a, r, &f->b, rb)) continue;
      twin = twin_of(f, r);
      if (twin >= 0) f->taken[twin] = 1;
    } else if (about(f, &f->a, r) || (deleted_in(&f->db, id, get(&f->a, r, ADDED), f->old) < 0 && !number_theirs(f, r) && !number_taken(f, r))) continue;
    else if (smap_get(&f->da.ids, id) >= 0 && !(bits_of(f, &f->a, r, 1) & FOLD_HERE)) continue; // (deleted here, its row's still there)
    if (twin < 0 && !next) next = top_of(f) + 1;
    clash(f, out, r, twin, twin < 0 ? next++ : 0);
  }
  return out->nnum;
}

// ---------- index.csv ----------
static int file_is(const Fold *f, const Sheet *s, int r) { return !f->in->file || (bits_of(f, s, r, 0) & (FOLD_HERE | FOLD_THERE)); } // (the one the row names, on either side)
static int helper_gone(const Fold *f, int c, const char *v, const char *uid) { // (what's in the cell stands for a file that neither side has)
  char p[700];
  int slice;
  return !*v || (f->in->file && helper_of(c, v, uid, p, sizeof p, &slice) && !(f->in->file(f->in->u, p, NULL) & (FOLD_HERE | FOLD_THERE)));
}
// One detail of an item that both have, and which differs: 1 theirs, 0 ours. v: what it was after the last sync, or NULL.
// thumb, folder: what's been said of the thumbnail and the category already (-1: they don't differ)
static int take_theirs(const Fold *f, int c, const char *name, int r, int q, const char *o, const char *t, const char *v, int thumb, int folder) {
  const int ours_as_was = v && !strcmp(v, o), theirs_as_was = v && !strcmp(v, t);
  if (c >= 0 && by_hand(c)) {
    const char *id = get(&f->a, r, ID);
    const int ko = edit_in(&f->ea, id, name), kt = edit_in(&f->eb, id, name);
    const char *vo = ko >= 0 ? cell(&f->ea.c, ko, f->ea.val) : NULL, *ao = ko >= 0 ? cell(&f->ea.c, ko, f->ea.at) : "";
    const char *vt = kt >= 0 ? cell(&f->eb.c, kt, f->eb.val) : NULL, *at = kt >= 0 ? cell(&f->eb.c, kt, f->eb.at) : "";
    const char *last = !vo ? vt : !vt ? vo : strcmp(at, ao) > 0 ? vt : vo;
    // (one side has changed it. The other may have too, and back again, after that. Or theirs is an older list that went
    //  over ours: the PC does that, and folds ours in after)
    if (theirs_as_was) return last && !strcmp(last, t) && new_edit(&f->ea, &f->eb, id, name, t);
    if (ours_as_was) return !last || strcmp(last, o) || (new_edit(&f->ea, &f->eb, id, name, t) && !new_edit(&f->eb, &f->ea, id, name, o));
    return last && !strcmp(last, t);
  }
  if (c == FILE_) { // (it's renamed with its category and levels)
    const int fo = file_is(f, &f->a, r), ft = file_is(f, &f->b, q);
    if (ft && !fo) return 1;
    if (theirs_as_was || ours_as_was) return !theirs_as_was;
    return fo && !ft ? 0 : folder == 1;
  }
  if (c == THUMB || c == PREVIEW || c == STREAM) {
    if (theirs_as_was) return helper_gone(f, c, o, get(&f->a, r, UID)) && *t;
    if (ours_as_was) return !helper_gone(f, c, t, get(&f->b, q, UID));
    return helper_gone(f, c, o, get(&f->a, r, UID)) && *t;
  }
  if ((c == HASH || c == TSIZE) && thumb >= 0) return thumb; // (whose thumbnail it is)
  if (ours_as_was) return *t != 0;
  if (theirs_as_was) return *o == 0;
  return !*o;
}
static void fold_row(Fold *f, LvFolded *out, const signed char *what, int r, int q) {
  const Heads *H = &f->H;
  const int rw0 = row_of(&f->w, get(&f->a, r, ID)), rw = rw0 >= 0 && same_item(&f->a, r, &f->w, rw0) ? rw0 : -1;
  int first = -1; // (the first column that differs: nearly always there's none)
  for (int k = 0; k < H->n && first < 0; k++) if (strcmp(cell(&f->a.c, r, H->a[k]), cell(&f->b.c, q, H->b[k]))) first = k;
  if (first < 0) { put_as(f, &f->a.c, r, H->a, H->is_a); return; }
  char **row = new_row(f, H->n);
  if (!row) return;
  int not_ours = 0, not_theirs = 0, thumb = -1, folder = -1;
  for (int pass = 0; pass < 2; pass++) for (int k = 0; k < H->n; k++) {
    const int c = what[k];
    if ((pass == 0) != (c == THUMB || c == CATEGORY)) continue; // (the thumbnail first: its size and colours go with it. And the category: so does the file)
    const char *o = cell(&f->a.c, r, H->a[k]), *t = cell(&f->b.c, q, H->b[k]);
    row[k] = (char *)o;
    if (H->a[k] >= 0 && H->b[k] < 0) { not_theirs |= *o != 0; continue; }
    if (H->a[k] < 0) { row[k] = (char *)t; not_ours |= *t != 0; continue; }
    if (!strcmp(o, t)) continue;
    const int th = take_theirs(f, c, H->h[k], r, q, o, t, rw >= 0 && H->w[k] >= 0 ? cell(&f->w.c, rw, H->w[k]) : NULL, thumb, folder);
    if (c == THUMB) thumb = th;
    if (c == CATEGORY) folder = th;
    if (th) { row[k] = (char *)t; not_ours = 1; } else not_theirs = 1;
  }
  put_row(f, row, H->n);
  if (not_ours) { out->here[LV_INDEX] = 1; out->changed++; }
  if (not_theirs) { out->there[LV_INDEX] = 1; out->t_changed++; }
}
static void fold_index(Fold *f, LvFolded *out) {
  if (!f->a.c.nrows && !f->b.c.nrows) return; // (neither side has one)
  if (heads(&f->H, &f->a.c, &f->b.c, &f->w.c) != 0) { f->oom = 1; return; }
  const Heads *H = &f->H;
  signed char *what = malloc((size_t)H->n + 1);
  if (!what) { f->oom = 1; return; }
  for (int k = 0; k < H->n; k++) { what[k] = -1; for (int c = 0; c < COLS; c++) if (!strcmp(H->h[k], COL[c])) what[k] = (signed char)c; }
  list_begin(f);
  put_row(f, H->h, H->n);
  int *here = &out->here[LV_INDEX], *there = &out->there[LV_INDEX];
  for (int k = 0; k < H->n; k++) { *here |= H->a[k] < 0; *there |= H->b[k] < 0; }
  for (int r = 1; r < f->a.c.nrows && !f->oom; r++) {
    const char *id = get(&f->a, r, ID);
    if (!*id || row_of(&f->a, id) != r) { if (f->a.c.ncells[r] > 1) put_as(f, &f->a.c, r, H->a, H->is_a); continue; } // (an odd one: left as it is)
    const int q = row_of(&f->b, id);
    int out_of_it = logged_gone(f, r);
    if (!out_of_it && q < 0) { // (gone from Drive without a word in the log, its file too: deleted there)
      const int rw = row_of(&f->w, id);
      out_of_it = rw >= 0 && same_item(&f->a, r, &f->w, rw) && (bits_of(f, &f->a, r, 0) & FOLD_STEP) && !(bits_of(f, &f->a, r, 1) & FOLD_THERE);
    }
    if (out_of_it) { *here = 1; out->gone++; if (q >= 0) { *there = 1; out->t_gone++; } continue; }
    if (smap_put(&f->alive, id, f->n) != 0) f->oom = 1;
    if (q >= 0) { fold_row(f, out, what, r, q); continue; }
    put_as(f, &f->a.c, r, H->a, H->is_a);
    *there = 1;
    out->t_added++;
  }
  for (int q = 1; q < f->b.c.nrows && !f->oom; q++) {
    const char *id = get(&f->b, q, ID), *added = get(&f->b, q, ADDED);
    if (!*id || row_of(&f->b, id) != q) continue;
    if (row_of(&f->a, id) >= 0) continue;
    int out_of_it = deleted_in(&f->db, id, added, f->old) >= 0 || (deleted_in(&f->da, id, added, f->old) >= 0 && about(f, &f->b, q));
    if (!out_of_it) { // (gone from here without a word in the log, its file too)
      const int rw = row_of(&f->w, id);
      out_of_it = rw >= 0 && same_item(&f->b, q, &f->w, rw) && (bits_of(f, &f->b, q, 0) & FOLD_STEP) && !(bits_of(f, &f->b, q, 1) & FOLD_HERE);
    }
    if (out_of_it) { *there = 1; out->t_gone++; continue; }
    if (smap_put(&f->alive, id, f->n) != 0) f->oom = 1;
    put_as(f, &f->b.c, q, H->b, H->is_b);
    *here = 1;
    out->added++;
  }
  free(what);
  const char *o = f->in->ours[LV_INDEX], *t = f->in->theirs[LV_INDEX];
  if (!f->oom) out->text[LV_INDEX] = !*here && f->a.c.nrows ? again(f, o) : !*there && f->b.c.nrows ? again(f, t) : text_of(f);
  heads_free(&f->H);
}

// ---------- views.csv ----------
enum { V_ID, V_UID, V_VIEWS, V_LAST, V_LIKES, V_LASTLIKE, V_SECS, VCOLS };
static const char *const VCOL[VCOLS] = {"id", "uid", "views", "last_viewed", "appreciations", "last_appreciated", "seconds_viewed"};
typedef struct { LvCsv c; int at[VCOLS]; SMap ids; } VSheet;
static int vsheet_read(VSheet *s, const char *text) {
  memset(s, 0, sizeof *s);
  for (int k = 0; k < VCOLS; k++) s->at[k] = -1;
  if (parse(&s->c, text) != 0) return -1;
  if (!s->c.nrows) return 0;
  for (int k = 0; k < VCOLS; k++) s->at[k] = col_of(s->c.rows[0], s->c.ncells[0], VCOL[k]);
  if (s->at[V_ID] < 0) return -2;
  if (smap_init(&s->ids, s->c.nrows, 0) != 0) return -1;
  for (int r = 1; r < s->c.nrows; r++) if (*cell(&s->c, r, s->at[V_ID])) smap_put(&s->ids, cell(&s->c, r, s->at[V_ID]), r);
  return 0;
}
static void vsheet_free(VSheet *s) { lv_csv_free(&s->c); smap_free(&s->ids); }
static const char *vget(const VSheet *s, int r, int c) { return cell(&s->c, r, s->at[c]); }
static double vnum(const VSheet *s, int r, int c) { const char *t = vget(s, r, c); return *t ? atof(t) : 0; }
static int vsame(const VSheet *x, int r, const VSheet *y, int q) {
  for (int c = V_VIEWS; c <= V_SECS; c++) {
    if (c == V_LAST || c == V_LASTLIKE) { if (strcmp(vget(x, r, c), vget(y, q, c))) return 0; }
    else if (fabs(vnum(x, r, c) - vnum(y, q, c)) > 0.04) return 0;
  }
  return 1;
}
static int vless(const VSheet *x, int r, const VSheet *y, int q) { // (x counted less than y: counts only go up, so y knows more)
  return vnum(x, r, V_VIEWS) < vnum(y, q, V_VIEWS) || vnum(x, r, V_LIKES) < vnum(y, q, V_LIKES) || vnum(x, r, V_SECS) < vnum(y, q, V_SECS) - 0.04;
}
static int vsheets_same(const VSheet *x, const VSheet *y) {
  if (x->ids.n != y->ids.n) return 0;
  for (int r = 1; r < x->c.nrows; r++) {
    const char *id = vget(x, r, V_ID);
    if (!*id || smap_get(&x->ids, id) != r) continue;
    const int q = smap_get(&y->ids, id);
    if (q < 0 || !vsame(x, r, y, q)) return 0;
  }
  return 1;
}
static double counted(double o, double t, double v, int sure) { return sure && o >= v && t >= v ? o + t - v : o > t ? o : t; }
static int fold_views(Fold *f, LvFolded *out) {
  VSheet a, b, w;
  int res = vsheet_read(&a, f->in->ours[LV_VIEWS]);
  const int rb = vsheet_read(&b, f->in->theirs[LV_VIEWS]);
  if (!res) res = rb;
  int known = 0; // (what they were; not known, the larger counts)
  if (vsheet_read(&w, f->in->unsure ? NULL : f->in->was[1]) != 0) vsheet_free(&w); else known = !f->in->unsure && (w.c.nrows > 0 || f->w.c.nrows > 0);
  int *here = &out->here[LV_VIEWS], *there = &out->there[LV_VIEWS];
  if (res == 0 && heads(&f->H, &a.c, &b.c, NULL) != 0) res = -1;
  if (res == 0) {
    const Heads *H = &f->H;
    const int ours_as_was = known && vsheets_same(&a, &w), theirs_as_was = known && vsheets_same(&b, &w), items = f->a.c.nrows || f->b.c.nrows;
    list_begin(f);
    put_row(f, H->h, H->n);
    for (int k = 0; k < H->n; k++) { *here |= H->a[k] < 0; *there |= H->b[k] < 0; }
    for (int r = 1; r < a.c.nrows && !f->oom; r++) {
      const char *id = vget(&a, r, V_ID);
      if (!*id || smap_get(&a.ids, id) != r) continue; // (a second row for one item: never read)
      int q = smap_get(&b.ids, id);
      const int alive = smap_get(&f->alive, id) >= 0;
      // (left over from a deleted one that had the number, on either side: it says nothing about this item)
      if (alive && q >= 0 && row_of(&f->b, id) < 0) { *there = 1; q = -1; }
      if (alive && row_of(&f->a, id) < 0) { *here = 1; if (q >= 0) put_as(f, &b.c, q, H->b, H->is_b); continue; }
      if (!alive && items) { *here = 1; *there |= q >= 0; continue; } // (nobody's: there's no such item)
      if (q < 0) { put_as(f, &a.c, r, H->a, H->is_a); *there = 1; continue; }
      if (vsame(&a, r, &b, q)) { put_as(f, &a.c, r, H->a, H->is_a); continue; }
      if (theirs_as_was && !vless(&a, r, &b, q)) { put_as(f, &a.c, r, H->a, H->is_a); *there = 1; continue; }
      if (ours_as_was && !vless(&b, q, &a, r)) { put_as(f, &b.c, q, H->b, H->is_b); *here = 1; out->counts++; continue; }
      const int v = known ? smap_get(&w.ids, id) : -1, sure = known && (v >= 0 || row_of(&f->w, id) >= 0);
      char **row = new_row(f, H->n);
      if (!row) break;
      for (int k = 0; k < H->n; k++) {
        const char *o = cell(&a.c, r, H->a[k]), *t = cell(&b.c, q, H->b[k]);
        const int c = col_of((char **)VCOL, VCOLS, H->h[k]);
        row[k] = (char *)(*o ? o : t);
        if (c == V_LAST || c == V_LASTLIKE) row[k] = (char *)(strcmp(t, o) > 0 ? t : o);
        if (c != V_VIEWS && c != V_LIKES && c != V_SECS) continue;
        char s[48];
        const double n = counted(vnum(&a, r, c), vnum(&b, q, c), v >= 0 ? vnum(&w, v, c) : 0, sure);
        if (c == V_SECS) lv_num_or_empty(round(n * 10.0) / 10.0, s, sizeof s); else snprintf(s, sizeof s, "%lld", (long long)n);
        if (strcmp(s, o)) row[k] = !strcmp(s, t) ? (char *)t : (char *)keep(f, strdup(s));
      }
      put_row(f, row, H->n);
      int more_o = 0, more_t = 0; // (is it what either has?)
      for (int k = 0; k < H->n; k++) { more_o |= strcmp(row[k], cell(&a.c, r, H->a[k])) != 0; more_t |= strcmp(row[k], cell(&b.c, q, H->b[k])) != 0; }
      *here |= more_o; *there |= more_t; out->counts += more_o;
    }
    for (int q = 1; q < b.c.nrows && !f->oom; q++) {
      const char *id = vget(&b, q, V_ID);
      if (!*id || smap_get(&b.ids, id) != q || smap_get(&a.ids, id) >= 0) continue;
      const int alive = smap_get(&f->alive, id) >= 0;
      if (alive ? row_of(&f->b, id) < 0 : items) { *there = 1; continue; }
      put_as(f, &b.c, q, H->b, H->is_b);
      *here = 1;
      out->counts++;
    }
    const char *o = f->in->ours[LV_VIEWS], *t = f->in->theirs[LV_VIEWS];
    if (!f->oom && (a.c.nrows || b.c.nrows)) out->text[LV_VIEWS] = !*here && a.c.nrows ? again(f, o) : !*there && b.c.nrows ? again(f, t) : text_of(f);
  }
  heads_free(&f->H);
  vsheet_free(&a); vsheet_free(&b); vsheet_free(&w);
  return res;
}

// ---------- the logs and the next number ----------
static void fold_deleted(Fold *f, LvFolded *out) {
  const Log *a = &f->da, *b = &f->db;
  int *here = &out->here[LV_DELETED], *there = &out->there[LV_DELETED];
  if (!a->c.nrows && !b->c.nrows) return;
  if (heads(&f->H, &a->c, &b->c, NULL) != 0) { f->oom = 1; return; }
  const Heads *H = &f->H;
  list_begin(f);
  put_row(f, H->h, H->n);
  for (int q = 1; q < b->c.nrows; q++) {
    const char *id = cell(&b->c, q, b->id);
    if (!*id) continue;
    if (smap_get(&f->alive, id) >= 0) { *there = 1; continue; } // (about another one that had the number: it would be deleted with it)
    put_as(f, &b->c, q, H->b, H->is_b);
    const int r = smap_get(&a->ids, id);
    if (smap_get(&b->ids, id) == q && (r < 0 || strcmp(cell(&b->c, q, b->at), cell(&a->c, r, a->at)) > 0)) *here = 1;
  }
  for (int r = 1; r < a->c.nrows; r++) {
    const char *id = cell(&a->c, r, a->id), *at = cell(&a->c, r, a->at), *uid = cell(&a->c, r, a->uid);
    if (!*id || smap_get(&a->ids, id) != r) continue;
    if (smap_get(&f->alive, id) >= 0) { *here = 1; continue; }
    if (*at && ms_of(at) < f->old) continue;
    const int q = smap_get(&b->ids, id);
    if (q >= 0 && strcmp(cell(&b->c, q, b->at), at) >= 0) continue;
    // (one that never was anywhere else: nobody needs to know, and another device may have given its number to something:
    //  that one's file may even be here, by a sync that ended before the lists were)
    if (q < 0 && row_of(&f->w, id) < 0 && row_of(&f->b, id) < 0 && smap_get(&f->dw.ids, id) < 0) {
      const int bits = f->in->file && *uid ? f->in->file(f->in->u, "", uid) : 0;
      if (!(bits & FOLD_STEP) || (bits & FOLD_HERE)) { *here = 1; continue; }
    }
    put_as(f, &a->c, r, H->a, H->is_a);
    *there = 1;
  }
  const char *o = f->in->ours[LV_DELETED], *t = f->in->theirs[LV_DELETED];
  if (!f->oom) out->text[LV_DELETED] = !*here && a->c.nrows ? again(f, o) : !*there && b->c.nrows ? again(f, t) : text_of(f);
  heads_free(&f->H);
}
static int dead(const Fold *f, const char *id) { // (an edit of what neither side has: it says nothing any more)
  return smap_get(&f->alive, id) < 0 && (f->a.c.nrows || f->b.c.nrows || smap_get(&f->da.ids, id) >= 0 || smap_get(&f->db.ids, id) >= 0);
}
static void fold_edits(Fold *f, LvFolded *out) {
  const Log *a = &f->ea, *b = &f->eb;
  int *here = &out->here[LV_EDITS], *there = &out->there[LV_EDITS];
  if (!a->c.nrows && !b->c.nrows) return;
  if (heads(&f->H, &a->c, &b->c, NULL) != 0) { f->oom = 1; return; }
  const Heads *H = &f->H;
  list_begin(f);
  put_row(f, H->h, H->n);
  for (int q = 1; q < b->c.nrows; q++) {
    const char *id = cell(&b->c, q, b->id), *co = cell(&b->c, q, b->col);
    if (!*id) continue;
    put_as(f, &b->c, q, H->b, H->is_b);
    if (*here || dead(f, id) || edit_in(b, id, co) != q) continue;
    const int r = edit_in(a, id, co);
    if (r < 0 || strcmp(cell(&b->c, q, b->at), cell(&a->c, r, a->at)) > 0) *here = 1;
  }
  for (int r = 1; r < a->c.nrows; r++) {
    const char *id = cell(&a->c, r, a->id), *co = cell(&a->c, r, a->col), *at = cell(&a->c, r, a->at);
    if (!*id || edit_in(a, id, co) != r || dead(f, id) || (*at && ms_of(at) < f->old)) continue;
    const int q = edit_in(b, id, co);
    if (q >= 0 && strcmp(cell(&b->c, q, b->at), at) >= 0) continue;
    put_as(f, &a->c, r, H->a, H->is_a);
    *there = 1;
  }
  const char *o = f->in->ours[LV_EDITS], *t = f->in->theirs[LV_EDITS];
  if (!f->oom) out->text[LV_EDITS] = !*here && a->c.nrows ? again(f, o) : !*there && b->c.nrows ? again(f, t) : text_of(f);
  heads_free(&f->H);
}
char *lv_fold_with_next(const char *s, long next) { // (state.json with this number for the next item; whatever else is in it stays. NULL: no memory)
  const char *k = s ? strstr(s, "\"nextUid\"") : NULL, *e = k ? strchr(k, ':') : NULL;
  const size_t l = (s ? strlen(s) : 0) + 48;
  char *n = malloc(l);
  if (!n) return NULL;
  if (e) {
    k = ++e;
    while (*e == ' ' || (*e >= '0' && *e <= '9')) e++;
    snprintf(n, l, "%.*s%ld%s", (int)(k - s), s, next, e);
  } else snprintf(n, l, "{\"nextUid\":%ld}", next);
  return n;
}
static void fold_state(Fold *f, LvFolded *out) {
  const char *o = f->in->ours[LV_STATE], *t = f->in->theirs[LV_STATE], *s = t ? t : o;
  if (!s) return;
  const long no = next_of(o), nt = next_of(t), top = top_of(f) + 1;
  const long need = top > no && top > nt ? top : no > nt ? no : nt;
  out->here[LV_STATE] = no != need;
  out->there[LV_STATE] = nt != need;
  if (next_of(s) == need) { out->text[LV_STATE] = again(f, s); return; }
  if (!(out->text[LV_STATE] = lv_fold_with_next(s, need))) f->oom = 1;
}

// ---------- all of it ----------
void lv_fold_free(LvFolded *o) {
  for (int k = 0; k < LV_LISTS; k++) free(o->text[k]);
  for (int k = 0; k < o->nnum; k++) { LvRenum *m = &o->num[k]; free(m->file); free(m->thumb); free(m->clip); free(m->stream); free(m->moves); }
  free(o->num);
  memset(o, 0, sizeof *o);
}
int lv_fold(const LvFoldIn *in, LvFolded *out) {
  memset(out, 0, sizeof *out);
  Fold *f = calloc(1, sizeof *f);
  if (!f) return -1;
  f->in = in;
  f->old = cutoff();
  int r[7] = {0};
  r[0] = sheet_read(&f->a, in->ours[LV_INDEX]); r[1] = sheet_read(&f->b, in->theirs[LV_INDEX]);
  if (sheet_read(&f->w, in->was[LV_INDEX]) != 0) sheet_free(&f->w); // (not known then)
  if (log_read(&f->dw, in->was[LV_DELETED], 0) != 0) { log_free(&f->dw); memset(&f->dw, 0, sizeof f->dw); }
  r[2] = log_read(&f->da, in->ours[LV_DELETED], 0); r[3] = log_read(&f->db, in->theirs[LV_DELETED], 0);
  r[4] = log_read(&f->ea, in->ours[LV_EDITS], 1); r[5] = log_read(&f->eb, in->theirs[LV_EDITS], 1);
  int res = 0;
  for (int k = 0; k < 6; k++) if (r[k] == -1 || (r[k] && !res)) res = r[k];
  if (res == 0) {
    int same = 0, other = 0;
    for (int k = 1; k < f->a.c.nrows; k++) {
      const int q = row_of(&f->b, get(&f->a, k, ID));
      if (q >= 0 && *get(&f->a, k, ID)) { if (same_item(&f->a, k, &f->b, q)) same++; else other++; }
    }
    f->kin = same > other;
    out->had = f->a.ids.n; out->t_had = f->b.ids.n;
    f->taken = calloc((size_t)f->b.c.nrows + 1, 1);
    if (!f->taken || smap_init(&f->alive, f->a.c.nrows + f->b.c.nrows, 0) != 0) f->oom = 1;
    if (!f->oom && clashes(f, out) == 0 && !f->oom) {
      fold_index(f, out);
      if (!f->oom) fold_deleted(f, out);
      if (!f->oom) fold_edits(f, out);
      if (!f->oom) r[6] = fold_views(f, out);
      if (r[6]) res = r[6];
      if (!f->oom && !res) fold_state(f, out);
      for (int k = 0; k < LV_LISTS; k++) { out->here[k] |= !in->ours[k] && out->text[k]; out->there[k] |= !in->theirs[k] && out->text[k]; }
    }
  }
  if (f->oom) res = -1;
  for (int k = 0; k < f->nmade; k++) free(f->made[k]);
  for (int k = 0; k < f->nown; k++) free(f->own[k]);
  free(f->made); free(f->own); free(f->rows); free(f->nc); free(f->taken);
  smap_free(&f->alive);
  heads_free(&f->H);
  sheet_free(&f->a); sheet_free(&f->b); sheet_free(&f->w);
  log_free(&f->da); log_free(&f->db); log_free(&f->dw); log_free(&f->ea); log_free(&f->eb);
  free(f);
  if (res) lv_fold_free(out);
  return res;
}

int lv_fold_renumber(char *text[LV_LISTS], const LvRenum *m, int n) {
  static const int LISTS[3] = {LV_INDEX, LV_VIEWS, LV_EDITS};
  char *done[3] = {0};
  SMap by = {0};
  int bad = smap_init(&by, n, 0) != 0;
  for (int k = 0; k < n && !bad; k++) smap_put(&by, m[k].id, k);
  for (int l = 0; l < 3 && !bad; l++) {
    if (!text[LISTS[l]]) continue;
    LvCsv c;
    if (parse(&c, text[LISTS[l]]) != 0) { bad = 1; break; }
    const char *const names[6] = {"id", "uid", "file", "thumb", "preview_id", "stream_id"};
    int at[6];
    for (int k = 0; k < 6; k++) at[k] = c.nrows ? col_of(c.rows[0], c.ncells[0], names[k]) : -1;
    for (int r = 1; r < c.nrows; r++) {
      const int k = at[0] >= 0 ? smap_get(&by, cell(&c, r, at[0])) : -1;
      if (k < 0) continue;
      const char *const v[6] = {m[k].nid, m[k].nuid, m[k].file, m[k].thumb, m[k].clip, m[k].stream};
      for (int j = 0; j < (l == 0 ? 6 : l == 1 ? 2 : 1); j++) if (v[j] && at[j] >= 0 && at[j] < c.ncells[r]) c.rows[r][at[j]] = (char *)v[j];
    }
    lv_oom = 0;
    done[l] = lv_csv_text(c.rows, c.ncells, c.nrows);
    bad = !done[l] || lv_oom;
    lv_oom = 0;
    lv_csv_free(&c);
  }
  smap_free(&by);
  // (and none of them is given to a new item)
  long top = 0;
  for (int k = 0; k < n; k++) if (number_of(m[k].nuid) > top) top = number_of(m[k].nuid);
  char *state = !bad && top >= next_of(text[LV_STATE]) ? lv_fold_with_next(text[LV_STATE], top + 1) : NULL;
  bad |= !state && top >= next_of(text[LV_STATE]);
  for (int l = 0; l < 3; l++) {
    if (bad) free(done[l]); else if (done[l]) { free(text[LISTS[l]]); text[LISTS[l]] = done[l]; }
  }
  if (state) { free(text[LV_STATE]); text[LV_STATE] = state; }
  return bad ? -1 : 0;
}

int lv_fold_files(const char *index, int discreet, void (*each)(void *u, const char *rel, const char *uid), void *u) {
  Sheet s;
  const int r0 = sheet_read(&s, index);
  for (int r = 1; r0 == 0 && r < s.c.nrows; r++) {
    char p[1200];
    int slice;
    const char *uid = get(&s, r, UID);
    if (!*get(&s, r, ID)) continue;
    media_of(get(&s, r, CATEGORY), get(&s, r, FILE_), discreet, p, sizeof p);
    each(u, p, uid);
    for (int k = 0; k < 3; k++) if (helper_of(HELPERS[k], get(&s, r, HELPERS[k]), uid, p, sizeof p, &slice)) each(u, p, NULL);
  }
  sheet_free(&s);
  return r0;
}

long lv_fold_next(const char *state) { return next_of(state); }
long lv_fold_top(const char *const text[LV_LISTS]) {
  Sheet s;
  Log l;
  long top = 0;
  if (sheet_read(&s, text[LV_INDEX]) == 0) top = top_in(&s, top);
  if (log_read(&l, text[LV_DELETED], 0) == 0) top = top_gone(&l, top);
  sheet_free(&s); log_free(&l);
  const long next = next_of(text[LV_STATE]);
  return next - 1 > top ? next - 1 : top;
}
int lv_fold_odd(const char *const text[LV_LISTS]) {
  Sheet s;
  VSheet v;
  Log d, e;
  const int r[4] = {sheet_read(&s, text[LV_INDEX]), vsheet_read(&v, text[LV_VIEWS]), log_read(&d, text[LV_DELETED], 0), log_read(&e, text[LV_EDITS], 1)};
  sheet_free(&s); vsheet_free(&v); log_free(&d); log_free(&e);
  int odd = 0;
  for (int k = 0; k < 4; k++) if (r[k] == -1 || (r[k] && !odd)) odd = r[k];
  return odd;
}

int lv_fold_all_in(const char *index, const char *other) {
  Sheet a, b;
  const int r1 = sheet_read(&a, index), r2 = sheet_read(&b, other);
  int r = r1 || r2 ? -1 : 1;
  for (int k = 1; r > 0 && k < a.c.nrows; k++) { const char *id = get(&a, k, ID); if (*id && row_of(&b, id) < 0) r = 0; }
  sheet_free(&a); sheet_free(&b);
  return r;
}
int lv_fold_undeleted(const char *ours, const char *merged, char **out) {
  Log a, b;
  *out = NULL;
  int r = log_read(&a, ours, 0), w = 0;
  const int r2 = log_read(&b, merged, 0);
  if (!r) r = r2;
  for (int k = 0; !r && k < a.c.nrows; k++) {
    if (k && *cell(&a.c, k, a.id) && smap_get(&b.ids, cell(&a.c, k, a.id)) < 0) continue;
    a.c.rows[w] = a.c.rows[k]; a.c.ncells[w++] = a.c.ncells[k];
  }
  if (!r && w < a.c.nrows) {
    lv_oom = 0;
    *out = lv_csv_text(a.c.rows, a.c.ncells, w);
    if (!*out || lv_oom) { free(*out); *out = NULL; r = -1; }
    lv_oom = 0;
  }
  log_free(&a); log_free(&b);
  return r ? -1 : 0;
}

// ---------- from one to the next, for the vault in memory ----------
static int one_more(void **p, int n, size_t size) { // (room for the n+1st: 1, or 0)
  if (*p && (n < 16 || n & (n - 1))) return 1; // (it grows at 16, 32, 64...)
  void *q = realloc(*p, (size_t)(n < 16 ? 16 : n * 2) * size);
  if (q) *p = q;
  return q != NULL;
}
void lv_take_free(LvTake *t) {
  lv_csv_free(&t->from); lv_csv_free(&t->to); lv_csv_free(&t->vfrom); lv_csv_free(&t->vto);
  for (int k = 0; t->path && k < t->nadd; k++) free(t->path[k]);
  free(t->path); free(t->bytes); free(t->cell); free(t->count); free(t->add); free(t->gone); free(t->uncount);
  memset(t, 0, sizeof *t);
}
int lv_take_make(LvTake *t, const char *from, const char *to, const char *vfrom, const char *vto) {
  memset(t, 0, sizeof *t);
  if (!to) return 0;
  Sheet a, b;
  VSheet va, vb;
  const int r1 = sheet_read(&a, from), r2 = sheet_read(&b, to), r3 = vsheet_read(&va, vfrom), r4 = vsheet_read(&vb, vto);
  int bad = r1 || r2 || r3 || r4;
  int *map = malloc((size_t)(b.nh + 1) * sizeof *map);
  if (!map) bad = 1;
  for (int k = 0; !bad && k < b.nh; k++) map[k] = a.nh ? col_of(a.c.rows[0], a.nh, b.c.rows[0][k]) : -1;
#define PUSH(list, n) (one_more((void **)&t->list, t->n, sizeof *t->list) ? &t->list[t->n++] : (bad = 1, NULL))
  for (int r = 1; !bad && r < b.c.nrows; r++) {
    const char *id = get(&b, r, ID);
    if (!*id || row_of(&b, id) != r) continue;
    const int q = row_of(&a, id);
    if (q < 0) { int *p = PUSH(add, nadd); if (p) *p = r; continue; }
    for (int k = 0; !bad && k < b.nh; k++) {
      const char *was = cell(&a.c, q, map[k]), *now = cell(&b.c, r, k);
      if (!strcmp(was, now)) continue;
      LvTakeCell *c = PUSH(cell, ncell);
      if (c) *c = (LvTakeCell){get(&a, q, ID), b.c.rows[0][k], was, now};
    }
  }
  for (int r = 1; !bad && r < a.c.nrows; r++) {
    const char *id = get(&a, r, ID);
    if (!*id || row_of(&a, id) != r || row_of(&b, id) >= 0) continue;
    const char **p = PUSH(gone, ngone);
    if (p) *p = id;
  }
  for (int r = 1; !bad && r < vb.c.nrows; r++) {
    const char *id = vget(&vb, r, V_ID);
    if (!*id || smap_get(&vb.ids, id) != r) continue;
    int q = smap_get(&va.ids, id);
    if (q >= 0 && row_of(&a, id) < 0) { // (what's left of another item's that had this number and was deleted)
      const char **p = PUSH(uncount, nuncount);
      if (p) *p = id;
      q = -1;
    }
    if (q >= 0 && vsame(&va, q, &vb, r)) continue;
    LvTakeCount *c = PUSH(count, ncount);
    if (c) *c = (LvTakeCount){id, vget(&vb, r, V_UID), vget(&vb, r, V_LAST), vget(&vb, r, V_LASTLIKE), (long long)(vnum(&vb, r, V_VIEWS) - vnum(&va, q, V_VIEWS)),
                              (long long)(vnum(&vb, r, V_LIKES) - vnum(&va, q, V_LIKES)), vnum(&vb, r, V_SECS) - vnum(&va, q, V_SECS)};
  }
  for (int r = 1; !bad && r < va.c.nrows; r++) {
    const char *id = vget(&va, r, V_ID);
    if (!*id || smap_get(&va.ids, id) != r || smap_get(&vb.ids, id) >= 0) continue;
    const char **p = PUSH(uncount, nuncount);
    if (p) *p = id;
  }
#undef PUSH
  if (!bad && t->nadd) { t->path = calloc((size_t)t->nadd, sizeof *t->path); t->bytes = calloc((size_t)t->nadd, sizeof *t->bytes); bad = !t->path || !t->bytes; }
  free(map);
  smap_free(&a.ids); smap_free(&b.ids); smap_free(&va.ids); smap_free(&vb.ids);
  t->from = a.c; t->to = b.c; t->vfrom = va.c; t->vto = vb.c; // (its words lie in these)
  if (bad) lv_take_free(t);
  return bad ? -1 : 0;
}
