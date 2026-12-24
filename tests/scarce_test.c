// What becomes of a vault when memory runs out or the memory card stops answering, at every place where either can: each
// call the vault's core makes for memory or to the card (tests/scarce.h) fails once, then all of memory from there on,
// then the card from there on (pulled out, or the battery gone). After each the vault is opened as after a restart:
// nothing that was in it may be missing or half there, what was said to be done must be there, and doing it again must
// end where it ends when nothing fails. scarce_test FIXTURES; LV_ALL=1: every single place (otherwise some are skipped).
#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef fopen
#undef fread
#undef fwrite
#undef fflush
#undef fclose
#undef rename
#undef remove
#undef mkdir
#undef rmdir
#undef truncate
#undef stat
#undef opendir
#undef readdir
#include "../src/core/favmerge.h"
#include "../src/core/lvcrypt.h"
#include "../src/core/pcsync.h"
#include "../src/core/vault.h"
#include <ftw.h>
#include <stdarg.h>
#include <stdio_ext.h>

// ---- what fails ----
enum { ONCE, MEMORY, CARD }; // (one call; every one for memory from that on; every one to the card)
static const char *const HOW[3] = {"one call failing", "memory gone", "the card gone"};
static struct { int on, how, hit, gone; long at, n; } F;
static int fails(int card) {
  if (!F.on || (F.how == MEMORY && card) || (F.how == CARD && !card)) return 0;
  if (++F.n == F.at) { F.hit = 1; F.gone = F.how != ONCE; }
  else if (!F.gone) return 0;
  errno = card ? EIO : ENOMEM;
  return 1;
}
static FILE *dev; // (/dev/urandom: neither)
void *s_malloc(size_t n) { return fails(0) ? NULL : malloc(n); }
void *s_calloc(size_t a, size_t b) { return fails(0) ? NULL : calloc(a, b); }
void *s_realloc(void *p, size_t n) { return fails(0) ? NULL : realloc(p, n); }
char *s_strdup(const char *s) { return fails(0) ? NULL : strdup(s); }
FILE *s_fopen(const char *path, const char *mode) {
  if (!strncmp(path, "/dev/", 5)) return dev = fopen(path, mode);
  return fails(1) ? NULL : fopen(path, mode);
}
// (half of it, then an error: what a full or failing card gives)
size_t s_fread(void *b, size_t size, size_t n, FILE *f) {
  if (f == dev || !fails(1)) return fread(b, size, n, f);
  const size_t got = F.gone ? 0 : fread(b, size, n / 2, f);
  f->_flags |= 0x20; // (as ferror() has it)
  return got;
}
size_t s_fwrite(const void *b, size_t size, size_t n, FILE *f) {
  if (!fails(1)) return fwrite(b, size, n, f);
  const size_t put = F.gone ? 0 : fwrite(b, size, n / 2, f);
  f->_flags |= 0x20;
  return put;
}
int s_fflush(FILE *f) { if (!fails(1)) return fflush(f); __fpurge(f); f->_flags |= 0x20; return EOF; }
int s_fclose(FILE *f) {
  if (f == dev) { dev = NULL; return fclose(f); }
  if (!fails(1)) return fclose(f);
  __fpurge(f); // (what wasn't on the card yet never gets there)
  fclose(f);
  errno = EIO;
  return EOF;
}
int s_rename(const char *a, const char *b) { return fails(1) ? -1 : rename(a, b); }
int s_remove(const char *path) { return fails(1) ? -1 : remove(path); }
int s_mkdir(const char *path, mode_t mode) { return fails(1) ? -1 : mkdir(path, mode); }
int s_rmdir(const char *path) { return fails(1) ? -1 : rmdir(path); }
int s_truncate(const char *path, off_t n) { return fails(1) ? -1 : truncate(path, n); }
int s_stat(const char *path, struct stat *st) { return fails(1) ? -1 : stat(path, st); }
DIR *s_opendir(const char *path) { return fails(1) ? NULL : opendir(path); }
struct dirent *s_readdir(DIR *d) { return fails(1) ? NULL : readdir(d); }

// ---- the vault: the golden one's files, put back for each go ----
static char root[300], now_[200];
static int bad, enc;
#define SAY(...) do { if (bad++ < 40) { printf("scarce: %s, ", now_); printf(__VA_ARGS__); printf("\n"); } } while (0)
typedef struct { char *rel; char *b; size_t n; int dir; } Kept;
static Kept kept[64];
static int nkept;
static size_t root_n;
static int keep_it(const char *p, const struct stat *st, int kind, struct FTW *w) {
  (void)w;
  if (!p[root_n]) return 0;
  Kept *k = &kept[nkept++];
  *k = (Kept){.rel = strdup(p + root_n), .dir = kind == FTW_D};
  if (k->dir) return 0;
  k->n = (size_t)st->st_size; k->b = malloc(k->n + 1);
  FILE *f = fopen(p, "rb");
  if (fread(k->b, 1, k->n, f) != k->n) abort();
  fclose(f);
  return 0;
}
static void keep_from(const char *from) {
  for (int k = 0; k < nkept; k++) { free(kept[k].rel); free(kept[k].b); }
  nkept = 0;
  root_n = strlen(from);
  nftw(from, keep_it, 16, FTW_PHYS);
}
static int gone_it(const char *p, const struct stat *st, int kind, struct FTW *w) { (void)st; (void)kind; (void)w; return remove(p); }
static void put(const char *rel, const void *b, size_t n) {
  char p[1000];
  snprintf(p, sizeof p, "%s%s", root, rel);
  FILE *f = fopen(p, "wb");
  if (!f || fwrite(b, 1, n, f) != n) abort();
  fclose(f);
}
static void reset(void) {
  nftw(root, gone_it, 16, FTW_DEPTH | FTW_PHYS);
  mkdir(root, 0777);
  for (int k = 0; k < nkept; k++) {
    char p[1000];
    snprintf(p, sizeof p, "%s%s", root, kept[k].rel);
    if (kept[k].dir) mkdir(p, 0777); else put(kept[k].rel, kept[k].b, kept[k].n);
  }
}
static int nstray;
static char stray[300];
static int stray_it(const char *p, const struct stat *st, int kind, struct FTW *w) { // (a file beside the vault's own)
  (void)st; (void)w;
  if (kind != FTW_F) return 0;
  const size_t n = strlen(p);
  if ((n > 5 && !strcmp(p + n - 5, ".part")) || (n > 4 && !strcmp(p + n - 4, ".old"))) { nstray++; snprintf(stray, sizeof stray, "%s", p + strlen(root)); }
  return 0;
}

// ---- a vault said in lines: every item (its row, and its file's bytes), every count, what the logs say ----
typedef struct { char **l; int n, cap; } Lines;
static uint8_t key[32];
static void lines_add(Lines *o, const char *fmt, ...) {
  va_list ap;
  char *s;
  va_start(ap, fmt);
  if (vasprintf(&s, fmt, ap) < 0) abort();
  va_end(ap);
  if (o->n == o->cap) o->l = realloc(o->l, (size_t)(o->cap = o->cap * 2 + 32) * sizeof *o->l);
  o->l[o->n++] = s;
}
static int by_text(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void lines_free(Lines *o) { for (int k = 0; k < o->n; k++) free(o->l[k]); free(o->l); *o = (Lines){0}; }
static int has(const Lines *o, const char *l) { return o->n && bsearch(&l, o->l, (size_t)o->n, sizeof *o->l, by_text) != NULL; }
static int has_key(const Lines *o, const char *l) { // (a line about the same thing: up to its first tab)
  const size_t n = strcspn(l, "\t") + 1;
  for (int k = 0; k < o->n; k++) if (!strncmp(o->l[k], l, n)) return 1;
  return 0;
}
static void said(const LvVault *v, Lines *o) {
  for (int i = 0; i < v->n; i++) {
    const LvItem *it = &v->items[i];
    char cells[9000];
    int at = 0;
    for (int c = 0; c < it->ncells; c++) at += snprintf(cells + at, sizeof cells - (size_t)at, "%s|", it->cells[c]);
    size_t n = 0;
    uint8_t *b = it->path ? lv_read_all(it->path, lv_key(v), &n) : NULL;
    unsigned h = 2166136261u;
    for (size_t k = 0; b && k < n; k++) h = (h ^ b[k]) * 16777619u;
    lines_add(o, "item %s\t%s file %s %zu %08x", it->id, cells, it->path ? strrchr(it->path, '/') + 1 : "missing", n, b ? h : 0);
    free(b);
  }
  for (int k = 0; k < v->nviews; k++) if (v->views[k].id[0]) lines_add(o, "views %s\t%lld %s %lld %s %.3f", v->views[k].id, v->views[k].views, v->views[k].last, v->views[k].likes, v->views[k].last_like, v->views[k].seconds);
}
static void said_logs(Lines *o) { // (each edit's id, column and value; each deletion's id: not when)
  static const char *const NAME[2] = {"/_app/deleted.csv", "/_app/edits.csv"};
  for (int w = 0; w < 2; w++) {
    char p[400];
    snprintf(p, sizeof p, "%s%s", root, NAME[w]);
    char *t = (char *)lv_read_all(p, enc ? key : NULL, NULL);
    if (!t) continue;
    LvCsv c;
    lv_csv_parse(t, &c);
    for (int r = 1; r < c.nrows; r++) if (c.ncells[r] >= 3) lines_add(o, w ? "edit %s %s\t%s" : "deleted %s\t", c.rows[r][0], c.rows[r][1], c.rows[r][2]);
    lv_csv_free(&c);
    free(t);
  }
}
static void name_it(LvVault *v) { // (named and unlocked, the key worked out once: that takes a tenth of a second)
  lv_vault_init(v, root);
  if (enc) { memcpy(v->key, key, 32); v->has_key = 1; }
}
static int open_it(LvVault *v) { const char *why; name_it(v); return lv_vault_load(v, &why); }
static int fresh(Lines *o) { // (as after a restart. 0, or -1: it can't be opened)
  LvVault v;
  *o = (Lines){0};
  if (open_it(&v) != 0) return -1;
  said(&v, o);
  lv_vault_free(&v);
  said_logs(o);
  qsort(o->l, (size_t)o->n, sizeof *o->l, by_text);
  int w = 0;
  for (int k = 0; k < o->n; k++) if (w && !strcmp(o->l[w - 1], o->l[k])) free(o->l[k]); else o->l[w++] = o->l[k]; // (a row in a log twice says nothing new)
  o->n = w;
  return 0;
}
static int same(const Lines *a, const Lines *b) {
  if (a->n != b->n) return 0;
  for (int k = 0; k < a->n; k++) if (strcmp(a->l[k], b->l[k])) return 0;
  return 1;
}
static void differ(const Lines *is, const Lines *want) {
  int m = 0;
  for (int k = 0; k < is->n && m < 3 && bad < 40; k++) if (!has(want, is->l[k])) { printf("    is      %.300s\n", is->l[k]); m++; }
  for (int k = 0; k < want->n && m < 6 && bad < 40; k++) if (!has(is, want->l[k])) { printf("    lacks   %.300s\n", want->l[k]); m++; }
}

// ---- what's done to it: 0 when it said that all of it was done ----
static LvVault V; // (loaded before anything fails; kept while it's tried again, as the app does)
static char long_tags[5000];
static int gate; // (which of its steps are done already, when it's gone on with)

static int do_edit(void) {
  if (!(gate & 1)) { if (lv_item_set(&V, 0, "tags", long_tags)) return -1; gate |= 1; }
  if (!(gate & 2)) { if (lv_item_set(&V, 1, "category", "Somewhere \xE3\x81\x82 else")) return -1; gate |= 2; }
  return lv_vault_save_index(&V);
}
static int do_views(void) {
  if (!gate) {
    gate = 1;
    lv_viewed(&V, &V.items[0], "2030-01-01T00:00:00.000Z");
    lv_liked(&V, &V.items[2], "2030-01-02T00:00:00.000Z");
    lv_add_seconds(&V, &V.items[0], 12.5);
  }
  return lv_vault_save_views(&V);
}
static int add(const LvNew *n, const void *b, size_t len) {
  const char *why = NULL;
  LvAdded a;
  if (!(gate & 1)) {
    memset(&a, 0, sizeof a);
    if (lv_vault_add_files(&V, n, b, len, "jpg", (const uint8_t *)"thumb", 5, 3, 4, &a, &why) != 0) { if (!why) SAY("it didn't say why"); return -1; }
    gate |= 1;
    const int in = lv_vault_add_memory(&V, n, &a);
    free(a.row);
    if (in != 0) return -2; // (on the card, not in the list: no memory)
  }
  return 0;
}
static int do_add(void) {
  const LvNew n = {.name = "A new one, \"quoted\"", .category = "New", .kind = "image", .tags = long_tags, .source = "https://example.com/1", .added = "2030-02-02T00:00:00.000Z",
                   .nsfw = 4, .quality = 2, .width = 30, .height = 40, .collection = "Together"};
  return add(&n, "the picture's bytes", 19);
}
static int do_bring(void) { // (a file already on the card, as a save's: written beside, then named)
  char from[400];
  snprintf(from, sizeof from, "%s.from", root);
  if (access(from, F_OK) != 0) { FILE *f = fopen(from, "wb"); for (int k = 0; k < 9000; k++) fputc(k * 7, f); fclose(f); }
  LvNew n = {.name = "Brought", .category = "New", .kind = "video", .tags = "", .source = "", .added = "2030-02-03T00:00:00.000Z", .from = from, .spare = 1};
  if (gate & 1) return 0;
  LvBring b = {0};
  lv_vault_bring_to(&V, &b);
  int r = lv_vault_bring(&b, &n, NULL, 9000);
  if (r == 0) { n.brought = b.path; n.from = NULL; r = add(&n, NULL, 9000); }
  lv_vault_bring_end(&b);
  return r;
}
static char *going, *noted_;
static int do_delete(void) {
  if (!(gate & 1)) {
    unsigned char drop[16] = {0};
    drop[1] = 1;
    free(going); going = NULL;
    const int n = lv_vault_remove(&V, drop, &going, NULL);
    if (n < 0) return -1;
    if (n != 1) { SAY("%d deleted", n); return -1; }
    gate |= 1;
  }
  if (lv_vault_save_index(&V) != 0) return -1;
  if (going) { lv_trash_lines(root, going); free(going); going = NULL; }
  return 0;
}
static int do_held(void) { // (a delete that may be taken back: the logs told of it only later)
  if (!(gate & 1)) {
    unsigned char drop[16] = {0};
    drop[2] = 1;
    free(going); going = NULL;
    if (lv_vault_remove(&V, drop, &going, &noted_) != 1) return -1;
    lv_vault_removed(noted_); noted_ = NULL;
    gate |= 1;
  }
  return lv_vault_save_index(&V);
}
static const char *TOLD;
static int do_pc(void) { // (what the PC sends when it syncs)
  LvPcSent s;
  memset(&s, 0, sizeof s);
  char *t = s_strdup(TOLD);
  int r = t ? lv_pc_read(&s, t, strlen(t)) : -1;
  if (r == 0) {
    while (lv_pc_apply(&s, &V, 2)) { }
    unsigned char *d = lv_pc_drop(&s, &V);
    char *tr = NULL;
    if (d && lv_vault_remove(&V, d, &tr, NULL) < 0) s.bad = 1;
    free(d);
    if (lv_vault_save_index(&V) != 0 || lv_vault_save_views(&V) != 0) r = -1;
    if (tr && r == 0) lv_trash_lines(root, tr);
    free(tr);
    if (s.bad) r = -1;
  }
  lv_pc_free(&s);
  return r;
}
static int do_merge(void) { // (the copies a Drive sync left, folded in as the vault's opened)
  LvVault m;
  name_it(&m);
  const int r = lv_vault_merge_conflicts(&m, NULL, NULL);
  lv_vault_free(&m);
  return r < 0 ? -1 : 0;
}
static int do_open(void) { // (nothing's done: only read)
  LvVault v;
  Lines is = {0}, want;
  const char *why = NULL;
  name_it(&v);
  const int r = lv_vault_load(&v, &why), un = v.unlisted;
  const int on = F.on;
  F.on = 0;
  if (r == 0) {
    said(&v, &is);
    LvVault w;
    open_it(&w);
    want = (Lines){0};
    said(&w, &want);
    lv_vault_free(&w);
    for (int k = 0; k < is.n || k < want.n; k++) {
      const char *a = k < is.n ? is.l[k] : "nothing", *b = k < want.n ? want.l[k] : "nothing";
      if (!strcmp(a, b)) continue;
      const char *fa = strstr(a, " file missing");
      if (un && fa && strstr(b, " file ") && fa - a == strstr(b, " file ") - b && !strncmp(a, b, (size_t)(fa - a))) continue; // (a folder not read, and it says so)
      SAY("opened with something missing"); if (bad < 40) printf("    is      %.300s\n    was     %.300s\n", a, b);
      break;
    }
    lines_free(&is); lines_free(&want);
  } else if (!why) SAY("not opened, and it didn't say why");
  F.on = on;
  lv_vault_free(&v);
  return r == 0 ? 0 : -1;
}

typedef struct { const char *name; int (*go)(void); int reads, copies; } Deed; // (reads: V isn't used; copies: what a Drive sync leaves is there)
static const Deed DEEDS[] = {
  {"opening it", do_open, 1, 0}, {"an edit", do_edit, 0, 0}, {"counts", do_views, 0, 0}, {"a save", do_add, 0, 0}, {"a big save", do_bring, 0, 0},
  {"a delete", do_delete, 0, 0}, {"a delete told later", do_held, 0, 0}, {"the PC's changes", do_pc, 0, 0}, {"a Drive sync's copies", do_merge, 1, 1},
};

// what a Drive sync leaves when both sides changed: an item only they have, one changed later there, one deleted
// there, one numbered like one of ours, their counts
static Kept copies[8];
static int ncopies;
static void copy_of(const char *rel, const char *text) {
  Kept *k = &copies[ncopies++];
  char tmp[400];
  snprintf(tmp, sizeof tmp, "%s.made", root);
  if (lv_write_all(tmp, enc ? key : NULL, text, strlen(text)) != 0) abort();
  FILE *f = fopen(tmp, "rb");
  k->b = malloc(100000); k->n = fread(k->b, 1, 100000, f); k->rel = strdup(rel);
  fclose(f);
  remove(tmp);
}
static void make_copies(void) {
  LvVault v;
  if (open_it(&v) != 0) abort();
  Lines o = {0};
  const LvItem *a = &v.items[0], *b = &v.items[1], *c = &v.items[2];
  static char t[20000];
  snprintf(t, sizeof t, "\xEF\xBB\xBFuid,id,file,original_name,category,kind,nsfw,quality,added,tags\r\n"
           "%s,%s,%s,%s,%s,%s,3,2,%s,theirs\r\n%s,%s,%s,%s,%s,%s,3,2,2031-01-01T00:00:00.000Z,another one\r\n000999,ZZnew,,from-pc.jpg,Faves,image,3,2,2030-11-17T10:00:00.000Z,\"%s\"\r\n",
           a->uid, a->id, a->file, "A", a->category, a->kind, a->added, c->uid, c->id, c->file, "C", c->category, c->kind, long_tags);
  copy_of("/index (from Drive).csv", t);
  snprintf(t, sizeof t, "id,uid,views,last_viewed,appreciations,last_appreciated,seconds_viewed\r\n%s,%s,50,2030-01-01T00:00:00.000Z,4,,12.5\r\nZZnew,000999,2,2030-01-01T00:00:00.000Z,0,,\r\n", a->id, a->uid);
  copy_of("/views (from Drive).csv", t);
  snprintf(t, sizeof t, "\xEF\xBB\xBFid,column,value,at\r\n%s,tags,theirs,2099-01-01T00:00:00.000Z", a->id);
  copy_of("/_app/edits (from Drive).csv", t);
  snprintf(t, sizeof t, "\xEF\xBB\xBFid,uid,deleted_at\r\n%s,,2099-01-01T00:00:00.000Z", b->id);
  copy_of("/_app/deleted (from Drive).csv", t);
  if (c->path) { // (their file under our item's number, as the sync leaves it)
    char rel[700];
    const char *p = c->path + strlen(root), *dot = strrchr(p, '.');
    snprintf(rel, sizeof rel, "%.*s (from Drive)%s", (int)(dot - p), p, dot);
    copy_of(rel, "theirs");
  }
  lv_vault_free(&v);
  lines_free(&o);
}
static void begin(const Deed *d) {
  reset();
  if (d->copies) for (int k = 0; k < ncopies; k++) put(copies[k].rel, copies[k].b, copies[k].n);
  gate = 0;
  if (!d->reads && open_it(&V) != 0) abort();
}
static void end(const Deed *d) {
  if (!d->reads) lv_vault_free(&V);
  char *rows[2];
  lv_logs_take(rows); // (what's waiting for the logs goes with the app)
  free(rows[0]); free(rows[1]);
  free(going); going = NULL;
  char from[400];
  snprintf(from, sizeof from, "%s.from", root);
  remove(from);
}

static void all_of(const Deed *d, int how, int step) {
  Lines before, after, is;
  begin(d);
  if (fresh(&before) != 0) { SAY("no vault to begin with"); return; }
  if (d->go() != 0) { SAY("it doesn't work with nothing failing"); return; }
  if (fresh(&after) != 0) { SAY("not to be opened after it"); return; }
  if (!d->reads || d->copies) if (same(&before, &after)) SAY("it changes nothing");
  end(d);
  // (the first hundred places each, then one in step)
  for (long at = 1, over = 0; !over && bad < 40; at += at < 100 ? 1 : step) {
    snprintf(now_, sizeof now_, "%s%s, %s: no. %ld", d->name, enc ? " (encrypted)" : "", HOW[how], at);
    begin(d);
    F.how = how; F.at = at; F.n = 0; F.hit = F.gone = 0; F.on = 1;
    const int r = d->go();
    F.on = 0;
    over = !F.hit;
    if (over && r != 0) SAY("it doesn't work with nothing failing");
    nstray = 0;
    if (how != CARD) { nftw(root, stray_it, 16, FTW_PHYS); if (nstray && !(r == 0 && how == ONCE)) SAY("%s was left behind", stray); }
    // as after a restart
    if (fresh(&is) != 0) { SAY("the vault can't be opened after it"); end(d); continue; }
    for (int k = 0; k < before.n; k++) if (!has_key(&is, before.l[k]) && has_key(&after, before.l[k])) { SAY("gone: %.200s", before.l[k]); break; }
    for (int k = 0; k < is.n; k++) {
      if (has(&before, is.l[k]) || has(&after, is.l[k]) || !strncmp(is.l[k], "edit ", 5) || !strncmp(is.l[k], "deleted ", 8)) continue;
      if (d->copies || (!strncmp(is.l[k], "views ", 6) && how != CARD)) continue; // (half of a merge, or a count of the three: put right below)
      SAY("neither as it was nor as it should be: %.300s", is.l[k]);
      break;
    }
    // (an edit or a delete in the list that the logs don't know of: the next sync would take it back)
    for (int k = 0; k < after.n && !d->copies; k++)
      if ((!strncmp(after.l[k], "edit ", 5) || !strncmp(after.l[k], "deleted ", 8)) && !has(&before, after.l[k]) && !has(&is, after.l[k]))
        for (int q = 0; q < before.n; q++) {
          char id[80];
          sscanf(after.l[k], "%*s %79s", id);
          if (strncmp(before.l[q], "item ", 5) || strncmp(before.l[q] + 5, id, strlen(id)) || before.l[q][5 + strlen(id)] != '\t') continue;
          if (after.l[k][0] == 'd' && !has_key(&is, before.l[q])) SAY("deleted, and no log says so: %s", id);
        }
    if (r == 0 && !d->copies && !same(&is, &after)) { SAY("said to be done, and it isn't"); differ(&is, &after); }
    lines_free(&is);
    if (r != 0 || d->copies) { // (a merge: each time the vault's opened)
      // again, with nothing failing: the app still running, or, the card gone, started again
      if (how == CARD) { end(d); gate = 0; if (!d->reads && open_it(&V) != 0) abort(); }
      const int added = how == CARD && (d->go == do_add || d->go == do_bring) && V.n > 3; // (its row had got there before the card went)
      if (added || r == -2) { /* (on the card, and in the list the next time) */ }
      else if (d->go() != 0) SAY("doing it again didn't work either");
      if (fresh(&is) != 0) SAY("the vault can't be opened after the second go");
      else if (!same(&is, &after)) { SAY("done again, and it isn't as it should be"); differ(&is, &after); }
      lines_free(&is);
    }
    end(d);
    if (over && getenv("LV_SHOW")) printf("scarce: %s was the last\n", now_);
  }
  lines_free(&before); lines_free(&after);
}

// the favourites of two devices made one list
static void favs(int how) {
  static const char *const T[3] = {"0\ts\tA\thttps://a\n0\ts\tB\thttps://b\n1\ts\tC\tc\n", "0\ts\tD\thttps://d\n0\ts\tA\thttps://a\n", "0\ts\tA\thttps://a\n1\ts\tC\tc\n"};
  static const char WANT[] = "0\ts\tD\thttps://d\n0\ts\tA\thttps://a\n0\ts\tB\thttps://b\n";
  char p[4][400];
  for (int k = 0; k < 4; k++) snprintf(p[k], sizeof p[k], "%s-fav%d.tsv", root, k);
  for (long at = 1, over = 0; !over && bad < 40; at++) {
    snprintf(now_, sizeof now_, "the favourites, %s: no. %ld", HOW[how], at);
    for (int k = 0; k < 3; k++) { FILE *f = fopen(p[k], "wb"); fputs(T[k], f); fclose(f); }
    remove(p[3]);
    F.how = how; F.at = at; F.n = 0; F.hit = F.gone = 0; F.on = 1;
    const int r = lv_favs_merge(p[0], p[1], p[2], p[3], NULL, NULL);
    F.on = 0;
    over = !F.hit;
    char *is = (char *)lv_read_all(p[3], NULL, NULL);
    if (r == 0 && (!is || strcmp(is, WANT))) SAY("said to be one list, and it's\n%s", is ? is : "(nothing)");
    if (r != 0 && is) SAY("no list, it says, and there's one");
    if (r != 0 && over) SAY("it doesn't work with nothing failing");
    free(is);
  }
  for (int k = 0; k < 4; k++) remove(p[k]);
}
// a new vault: none, or a whole one
static void create(int how) {
  char p[400];
  snprintf(p, sizeof p, "%s/New/here", root);
  for (long at = 1, over = 0; !over && bad < 40; at++) {
    snprintf(now_, sizeof now_, "a new vault, %s: no. %ld", HOW[how], at);
    nftw(p, gone_it, 16, FTW_DEPTH | FTW_PHYS);
    const char *why = NULL;
    F.how = how; F.at = at; F.n = 0; F.hit = F.gone = 0; F.on = 1;
    const int r = lv_vault_create(p, &why);
    F.on = 0;
    over = !F.hit;
    if (r != 0 && !why) SAY("it didn't say why");
    LvVault v;
    lv_vault_init(&v, p);
    const int is = lv_is_vault(p) && lv_vault_load(&v, &why) == 0 && v.nhead == 21;
    if (r == 0 && !is) SAY("said to be there, and it isn't");
    if (lv_is_vault(p) && !is) SAY("half a vault");
    lv_vault_free(&v);
    if (r != 0 && lv_vault_create(p, &why) != 0 && !is) SAY("nor the second time: %s", why);
  }
}

int main(int argc, char **argv) {
  if (argc < 2) return 2;
  const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", *const only = getenv("ONLY");
  for (size_t k = 0; k + 20 < sizeof long_tags; k += strlen(long_tags + k)) snprintf(long_tags + k, 20, "%stag_%d,\"q\"", k ? " " : "", (int)k);
  for (enc = 0; enc < 2; enc++) {
    char from[600];
    const char *why;
    snprintf(from, sizeof from, "%s/%s", argv[1], enc ? "golden-untraceable" : "golden-vault");
    snprintf(root, sizeof root, "%s/lv-scarce-%d", tmp, (int)getpid());
    keep_from(from);
    reset();
    if (enc) { LvVault v; lv_vault_init(&v, root); if (lv_vault_unlock(&v, "hunter2") != 1) { printf("scarce: the golden vault's password\n"); return 1; } memcpy(key, v.key, 32); lv_vault_free(&v); }
    // (one item more, with a file and tags of its own, and a view for it: the golden one has three, some without)
    if (open_it(&V) != 0) return 1;
    const LvNew n = {.name = "\xE9\x95\xB7\xE3\x81\x84\xE5\x90\x8D\xE5\x89\x8D", .category = "More", .kind = "image", .tags = "one two", .source = "https://example.com/0", .added = "2029-01-01T00:00:00.000Z", .width = 3, .height = 4};
    while (V.n < 3) if (lv_vault_add(&V, &n, (const uint8_t *)"another", 7, "png", (const uint8_t *)"t", 1, 1, 1, &why) != 0) return 1;
    lv_viewed(&V, &V.items[1], "2029-02-01T00:00:00.000Z");
    if (lv_vault_save_views(&V) != 0) return 1;
    static char told[9000];
    snprintf(told, sizeof told, "{\"edits\":[[\"%s\",\"tags\",\"from the PC\"],[\"%s\",\"quality\",\"3\"]],\"views\":[[\"%s\",77,\"2030-03-03T00:00:00.000Z\",5,\"\",60]],\"delete\":[\"%s\"]}",
             V.items[0].id, V.items[2].id, V.items[0].id, V.items[1].id);
    TOLD = told;
    lv_vault_free(&V);
    keep_from(root);
    ncopies = 0;
    make_copies();
    for (int how = 0; how < 3; how++) {
      for (size_t k = 0; k < sizeof DEEDS / sizeof *DEEDS; k++) if (!only || strstr(DEEDS[k].name, only)) all_of(&DEEDS[k], how, getenv("LV_ALL") ? 1 : 7);
      if (!enc && (!only || !strcmp(only, "favs"))) favs(how);
      if (!enc && (!only || !strcmp(only, "new"))) create(how);
    }
    for (int k = 0; k < ncopies; k++) { free(copies[k].rel); free(copies[k].b); }
    nftw(root, gone_it, 16, FTW_DEPTH | FTW_PHYS);
  }
  if (!bad) printf("scarce: all passed\n");
  return bad != 0;
}
