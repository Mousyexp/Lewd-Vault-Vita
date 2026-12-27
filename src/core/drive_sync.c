// A vault kept in step with its folder in Google Drive, as src-tauri/src/gdrive.rs does it on the PC: "Lewd Vault" in My
// Drive ("Lewd Vault (encrypted)" for an Untraceable one), the paths in it, and what doesn't go there: _app/cache,
// _app/.incoming, _app/backups, _trash, *.part, the app's own *.old, copies kept beside a file.
//
// Its five lists (index.csv, views.csv, what was deleted and edited, the next number) are never sent over another
// device's: they're made one, row by row and detail by detail, by what both had after the last sync (lists.h, fold.h).
// Every other file goes by the same: changed on one side it goes to the other; gone from one, and unchanged on the other
// since, it goes there too, to the trash; a new name is only that, nothing is sent again for it. The files go first and
// ours of the lists last, so that no list there ever names a file that isn't there; what's deleted there goes after them.
//
// The vault may be open in the app, and used, all the while: what a sync has for it is done by the app itself, a little at
// a time (lists_card.h). What's been done until then is kept when a sync is cut off, wherever it is; what it knows of
// the last one is in the vault, _app/cache/drive (encrypted like all else in it):
//   synced   each file as both had it       note, l0…l4-<md5>   the lists' part (lists.h)
//   ups      the ids noted for what goes up, before it does: what got there is known for ours, wherever a sync breaks off
//   <md5>    a big file's bytes that came so far
#include "drive_in.h"
#include "lists.h"
#include "lvcrypt.h"
#include "smap.h"
#include "vault.h"
#include <errno.h>
#include <pthread.h>
#include <psp2/io/devctl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#define STATE "_app/cache/drive"
#define ASIDE ".drive.old"       // (a file's name while the one from Drive takes its place)
#define CONFLICT " (from Drive"  // (Drive's version of one that isn't an item's and was changed on both sides: kept beside ours. "one (from Drive).txt", "one (from Drive 2).txt")
#define NO_READING "The vault's folders couldn't all be read from the memory card. Nothing was changed."

int drv_sync_flags, drv_sync_has_key;
char drv_sync_root[600], drv_sync_folder[80];
uint8_t drv_sync_key[32];
const LvHost *drive_host;

// ---------- one table for all: each path, here, in Drive, and as both had it ----------
typedef struct Block { struct Block *next; size_t n, cap; char b[]; } Block;
static const char *keep(Block **p, const char *s) { // (words that stay until the sync is over. NULL: no memory)
  const size_t n = strlen(s) + 1;
  if (!*p || (*p)->cap - (*p)->n < n) {
    const size_t cap = n > 32000 ? n : 32000;
    Block *b = malloc(sizeof *b + cap);
    if (!b) return NULL;
    b->next = *p; b->n = 0; b->cap = cap;
    *p = b;
  }
  char *t = (*p)->b + (*p)->n;
  (*p)->n += n;
  return memcpy(t, s, n);
}
static void let_go(Block **p) { while (*p) { Block *b = (*p)->next; free(*p); *p = b; } }
#define SMAP_OF(p) {.paths = p}

typedef struct {
  const char *path;
  uint8_t here, there, both, step, noted, failed, sent; // (step: both had it after the last sync; noted: it's been sent since, by an id in `ups`; sent: in this one, or renamed there)
  uint8_t twin;                           // (what this device last had there is another file than the one that counts now)
  unsigned seen;                          // (lv_trashed, as it was looked for here)
  int64_t size, mtime;                    // here (ms)
  char own5[33];                          // its md5, once it's been read
  const char *id, *dir; int64_t tsize; char md5[33];             // in Drive (dir: the folder's id)
  const char *bid; int64_t bsize, bmtime; char bmd5[33];         // when both had it: Drive's id and md5, its size and time here
} Ent;
static Ent *E;
static int nE, capE;
static SMap by_path;
static Block *words;
static struct {
  char why[200];          // (what went wrong: the first of it)
  int oom, stop, unread;  // (all of it is over: no memory; no way through to Drive, signed out; something here couldn't be read)
  int first, fresh;       // (this vault was never in step with this folder; the last sync ended a moment ago)
  long long ended;        // (when that was)
  LvCard card;
  char root_id[80];
  long new_from;          // (an item with this number, or a higher one, has been saved since the sync began)
  int full;               // (Drive is)
  int no_room; int64_t no_room_n, room; // (what didn't fit on the card; what's free on it, -1: not known)
  int dirty; uint64_t saved;
  int own_new;            // (which files have which numbers is to be looked through again)
  int taking;             // (lists_card.c is putting Drive's items in: their files aren't here before they're fetched)
  int lists_known, sending; // (the lists in Drive have just been looked at; ours are about to go over them)
} R;
static struct { char id[80], md5[33]; } L[LV_LISTS]; // (the lists in Drive)
static char list_id[LV_LISTS][80];                   // (and which files they were when last seen)
static char at5[LV_LISTS][33];                       // (their versions as Drive's list of all its files told them, when that was looked at last)

static void because(const char *why) { if (!R.why[0]) snprintf(R.why, sizeof R.why, "%s", why && *why ? why : "The sync was cut off"); }
static int no_mem(void) { R.oom = 1; because("Not enough memory to compare the vault with your Drive"); return -1; }
static int ended(void) { return drv_cancel || R.oom || R.stop || R.unread; }
// (a call to Drive that failed for good: is there any use in going on? 1: no)
static int trouble(const char *why) {
  if (drv_cancel) return 1;
  if (why && !strcmp(why, FULL)) R.full = 1;
  if (drv_patience <= 0 || !lv_net_online() || (why && (!strcmp(why, SIGNED_OUT) || !strcmp(why, SIGNED_OUT_WEEK) || !strcmp(why, NO_KEY) || !strcmp(why, NOT_ON)))) { R.stop = 1; because(why); }
  return R.stop;
}
static int ent(const char *path) { // (its place in the table, a new one if there's none. -1: no memory)
  const int k = smap_get(&by_path, path);
  if (k >= 0) return k;
  if (nE == capE) {
    const int c = capE ? capE * 2 : 512;
    Ent *e = realloc(E, (size_t)c * sizeof *e);
    if (!e) return no_mem();
    E = e; capE = c;
  }
  const char *p = keep(&words, path);
  if (!p || smap_put(&by_path, p, nE) != 0) return no_mem();
  memset(&E[nE], 0, sizeof *E);
  E[nE].path = p;
  return nE++;
}
static void full_path(int k, char *o, size_t cap) { snprintf(o, cap, "%s/%s", R.card.root, E[k].path); }
static const char *name_of(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }
static int is_app(const char *path) { return !strncmp(path, "_app/", 5); }
static int64_t ms_of(const struct stat *st) { return (int64_t)st->st_mtime * 1000; }
static void here_is(int k, int64_t size, int64_t mtime) {
  Ent *e = &E[k];
  if (!e->here || e->size != size || e->mtime != mtime) e->own5[0] = 0;
  if (!e->here) R.own_new = 1;
  e->here = 1; e->size = size; e->mtime = mtime;
  e->seen = lv_trashed;
}
static void here_not(int k) { if (E[k].here) R.own_new = 1; E[k].here = 0; E[k].own5[0] = 0; }
static int look(int k) { // (it as it is on the card now: 1 it's here, 0 it isn't, -1: that can't be told)
  char p[1500];
  struct stat st;
  full_path(k, p, sizeof p);
  if (stat(p, &st) != 0) { if (errno != ENOENT && errno != ENOTDIR) return -1; here_not(k); return 0; }
  here_is(k, st.st_size, ms_of(&st));
  return 1;
}
static SMap folders = SMAP_OF(0); // (the folders' ids: each once)
static const char *folder(const char *id) {
  const int k = smap_get(&folders, id);
  if (k >= 0) return folders.k[smap_at(&folders, id)];
  const char *s = keep(&words, id);
  if (!s || smap_put(&folders, s, 0) != 0) { no_mem(); return NULL; }
  return s;
}
static void there_is(int k, const char *id, const char *dir, const char *md5, int64_t size) {
  Ent *e = &E[k];
  if (!e->there) R.own_new = 1;
  if (!e->id || strcmp(e->id, id)) e->id = e->bid && !strcmp(e->bid, id) ? e->bid : keep(&words, id);
  e->dir = folder(dir);
  if (!e->id || !e->dir) { e->there = 0; no_mem(); return; }
  snprintf(e->md5, sizeof e->md5, "%s", md5);
  e->tsize = size;
  e->there = 1;
}
static void there_not(int k) { if (E[k].there) R.own_new = 1; E[k].there = 0; }
static void both_is(int k, const char *id, const char *md5, int64_t size, int64_t mtime) {
  Ent *e = &E[k];
  if (!e->bid || strcmp(e->bid, id)) e->bid = e->id && !strcmp(e->id, id) ? e->id : keep(&words, id);
  if (!e->bid) { e->both = 0; no_mem(); return; }
  snprintf(e->bmd5, sizeof e->bmd5, "%s", md5);
  e->bsize = size; e->bmtime = mtime;
  e->both = 1; e->noted = 0;
  R.dirty++;
}
static void both_not(int k) { if (E[k].both) R.dirty++; E[k].both = E[k].noted = 0; }
static const char *ours5(int k) { // (the md5 of what's here, "": it can't be read, or it's stopped)
  Ent *e = &E[k];
  if (!e->own5[0]) {
    char p[1500];
    full_path(k, p, sizeof p);
    drv_file_is(e->path);
    if (lv_md5_file(p, e->own5, &drv_cancel) != 0) e->own5[0] = 0;
  }
  return e->own5;
}
static int new_here(int k) { // (it's been changed here since both had it. One that only has another time hasn't)
  Ent *e = &E[k];
  if (e->size != e->bsize) return 1;
  if (e->mtime == e->bmtime) return 0;
  if (strcmp(ours5(k), e->bmd5)) return 1;
  e->bmtime = e->mtime;
  R.dirty++;
  return 0;
}
static int same_in_both(int k) { return E[k].size == E[k].tsize && (((E[k].both && !strcmp(E[k].bmd5, E[k].md5) && !new_here(k))) || !strcmp(ours5(k), E[k].md5)); }

// Which files have which number (an item's own, in whatever folder)
typedef struct { long n; int e; } Own;
static Own *own;
static int nown;
static int cmp_own(const void *a, const void *b) { const Own *x = a, *y = b; return x->n != y->n ? (x->n < y->n ? -1 : 1) : x->e - y->e; }
static int own_from(long n) { // (the first with that number)
  if (R.own_new) {
    free(own);
    nown = 0;
    if (!(own = malloc((size_t)(nE + 1) * sizeof *own))) { no_mem(); return 0; }
    for (int k = 0; k < nE; k++) {
      int helper;
      const long m = E[k].here || E[k].there || E[k].step ? lv_file_number(E[k].path, &helper) : 0;
      if (m && !helper) own[nown++] = (Own){m, k};
    }
    qsort(own, (size_t)nown, sizeof *own, cmp_own);
    R.own_new = 0;
  }
  int a = 0, b = nown;
  while (a < b) { const int m = (a + b) / 2; if (own[m].n < n) a = m + 1; else b = m; }
  return a;
}
#define OWN_EACH(j, no) for (int j = own_from(no); j < nown && own[j].n == (no); j++)

// ---------- the card ----------
static int is_copy(const char *rel) {
  for (const char *c = rel; (c = strstr(c, CONFLICT)); c++) {
    const char *e = c + sizeof CONFLICT - 1;
    if (*e == ' ' && e[1] >= '0' && e[1] <= '9') e += 1 + strspn(e + 1, "0123456789");
    if (*e == ')') return 1;
  }
  return 0;
}
static int ok_path(const char *rel) {
  int deep = 0;
  for (const char *p = rel, *s = rel;; p++) {
    if (*p && *p != '/') continue;
    if (p - s > 240) return 0; // (a name longer than a card takes)
    if (!strncmp(s, ".lewd-vault-probe", 17) || !strncasecmp(s, "desktop.ini", 11)) return 0;
    if (!*p) break;
    s = p + 1;
    deep++;
  }
  const size_t n = strlen(rel);
  if (deep > 11 || n > 800) return 0; // (further down than walk looks, or longer than it keeps: left alone on both sides)
  if (!strcmp(rel, "_app/cache") || !strncmp(rel, "_app/cache/", 11) || !strncmp(rel, "_app/.incoming", 14) || !strncmp(rel, "_app/backups", 12)) return 0;
  if (!strcmp(rel, "_trash") || !strncmp(rel, "_trash/", 7)) return 0; // (deleted files stay on the device that deleted them)
  if (n >= 5 && !strcmp(rel + n - 5, ".part")) return 0;
  if (n >= 4 && !strcmp(rel + n - 4, ".old") && (!strncasecmp(rel, "_app/", 5) || !strcasecmp(rel, "index.csv.old") || !strcasecmp(rel, "views.csv.old"))) return 0; // (lv_write_all's: the app's own file as it was before)
  return !is_copy(rel) && !strstr(rel, ASIDE);
}
static int list_of(const char *rel) { for (int k = 0; k < LV_LISTS; k++) if (!strcasecmp(rel, LV_LIST[k])) return k; return -1; }

// (looked through on a thread of its own while Drive is asked for its list. Each file's size and time come with its folder's
//  list: asked for one by one, the card looked the folder through again for each. The first eight are asked for too: were the
//  two ever to differ, all are)
typedef struct { const char *path; int64_t size, mtime; } Local;
static struct { Local *l; int n, cap, agree; Block *words; volatile int off; int lost; unsigned trashed; } W; // (lost: 1 no memory for it, 2 something couldn't be read)
static void local_put(const char *path, int64_t size, int64_t at) {
  if (W.n == W.cap) {
    const int c = W.cap ? W.cap * 2 : 512;
    Local *l = realloc(W.l, (size_t)c * sizeof *l);
    if (!l) { W.lost = 1; return; }
    W.l = l; W.cap = c;
  }
  const char *p = keep(&W.words, path);
  if (!p) { W.lost = 1; return; }
  W.l[W.n++] = (Local){p, size, at};
}
// (a sync stopped by the power going, between the old file's leaving and the new one's coming: the old one back in its
//  place. Else it would be missing, count as deleted here, and go from Drive too)
static void walk_mend(char *rel) {
  char was[1520], full[1500];
  struct stat st;
  snprintf(was, sizeof was, "%s/%s", drv_sync_root, rel);
  rel[strlen(rel) - (sizeof ASIDE - 1)] = 0;
  snprintf(full, sizeof full, "%s/%s", drv_sync_root, rel);
  if (stat(full, &st) == 0) { remove(was); return; } // (the new one had come: listed already)
  if (rename(was, full) == 0 && stat(full, &st) == 0) local_put(rel, st.st_size, ms_of(&st)); else W.lost = 2;
}
static void walk(const char *rel, int depth) {
  if (depth > 12) return;
  char *aside[4], dir[1100];
  int na = 0, r = 0;
  snprintf(dir, sizeof dir, "%s%s%s", drv_sync_root, rel[0] ? "/" : "", rel);
  const SceUID d = sceIoDopen(dir);
  if (d < 0) { W.lost = 2; return; }
  SceIoDirent e;
  while (!W.lost && !drv_cancel && !W.off && (memset(&e, 0, sizeof e), r = sceIoDread(d, &e)) > 0) {
    if (!strcmp(e.d_name, ".") || !strcmp(e.d_name, "..")) continue;
    char r2[900], full[1500];
    snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", e.d_name);
    const size_t rn = strlen(r2);
    if (rn >= sizeof ASIDE && !strcmp(r2 + rn - (sizeof ASIDE - 1), ASIDE)) { if (na < 4 && (aside[na] = strdup(r2))) na++; else W.lost = 1; continue; }
    snprintf(full, sizeof full, "%s/%s", drv_sync_root, r2);
    if (rn > 11 && !strcmp(r2 + rn - 11, ".drive.part")) { remove(full); continue; } // (an earlier version's, broken off)
    if (!ok_path(r2) || list_of(r2) >= 0) continue;
    if (SCE_S_ISDIR(e.d_stat.st_mode)) { walk(r2, depth + 1); continue; }
    time_t t = 0;
    sceRtcGetTime_t(&e.d_stat.st_mtime, &t);
    int64_t size = e.d_stat.st_size, at = (int64_t)t * 1000;
    if (W.agree < 8) {
      struct stat st;
      if (stat(full, &st) != 0) { if (errno != ENOENT) W.lost = 2; continue; } // (gone since: gone)
      W.agree = W.agree >= 0 && size == st.st_size && at == ms_of(&st) ? W.agree + 1 : -1;
      size = st.st_size; at = ms_of(&st);
    }
    local_put(r2, size, at);
  }
  if (r < 0) W.lost = 2;
  sceIoDclose(d);
  for (int k = 0; k < na; k++) { if (!W.lost) walk_mend(aside[k]); free(aside[k]); }
}
static void *walk_main(void *arg) { (void)arg; walk("", 0); return NULL; }
static void walked(void) { // (into the table)
  for (int k = 0; k < W.n && !R.oom; k++) {
    const int e = ent(W.l[k].path);
    if (e >= 0) { here_is(e, W.l[k].size, W.l[k].mtime); E[e].seen = W.trashed; }
  }
  free(W.l);
  W.l = NULL; W.n = W.cap = 0;
  let_go(&W.words);
}

static void state_path(const char *name, char *o, size_t cap) { snprintf(o, cap, "%s/" STATE "/%s", R.card.root, name); }
static const uint8_t *key_of(void) { return R.card.has_key ? R.card.key : NULL; }
static char *state_read(const char *name) {
  char p[800];
  size_t n;
  state_path(name, p, sizeof p);
  char *t = (char *)lv_read_all(p, key_of(), &n);
  if (!t) { lv_write_mend(p); t = (char *)lv_read_all(p, key_of(), &n); } // (a write of it cut short)
  return t;
}
static void folders_for(const char *file) {
  char p[1500];
  snprintf(p, sizeof p, "%s", file);
  for (char *s = strchr(p, ':') ? strchr(strchr(p, ':'), '/') : strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; sceIoMkdir(p, 0777); *s = '/'; }
}
static int state_write(const char *name, const void *b, size_t n) {
  char p[800];
  state_path(name, p, sizeof p);
  if (lv_write_all(p, key_of(), b, n) == 0) return 0;
  folders_for(p);
  if (lv_write_all(p, key_of(), b, n) == 0) return 0;
  because("The memory card can't be written to");
  return -1;
}
static void state_drop(const char *name) { char p[800]; state_path(name, p, sizeof p); remove(p); }

// (folders that Drive's list of files may not tell of yet: this sync has made them, or the last one, a moment ago. Without a name:
//  not asked about yet)
static struct { const char *id, *name, *parent; } K[64];
static int nK;
static void new_dir(const char *id, const char *name, const char *parent) { if (id && nK < 64) { K[nK].id = id; K[nK].name = name; K[nK++].parent = parent; } }

// (what's there twice: the one that doesn't count)
typedef struct { int k, had, mine; char id[80], md5[33]; } Twin; // (k: whose path; below 0: -1 - k is a list. had: it says what both had there. mine: this device has sent it)
static Twin *T;
static int nT, capT;
static SMap put_by = SMAP_OF(0); // (the ids of those that this device has sent, and that don't count any more: noted until they're gone. 1: it is, or it does count again)
static SMap went = SMAP_OF(0); // (what this device has deleted there: this sync, or the last one, a moment ago (0). Drive's list may tell of it still)
static void it_went(const char *id) {
  if (smap_get(&went, id) >= 0) { smap_set(&went, id, 1); return; }
  const char *s = keep(&words, id);
  if (s) smap_put(&went, s, 1);
}
static void is_mine(const char *id) {
  if (!id || !id[0]) return;
  if (smap_get(&put_by, id) >= 0) { smap_set(&put_by, id, 0); return; }
  const char *s = keep(&words, id);
  if (!s || smap_put(&put_by, s, 0) != 0) no_mem();
}

// ---------- what both had after the last sync ----------
typedef struct { char *s; size_t n, cap; int bad; } Text;
static void add(Text *t, const char *f, ...) {
  for (int go = 0; go < 2 && !t->bad; go++) {
    va_list a;
    va_start(a, f);
    const int k = vsnprintf(t->s ? t->s + t->n : NULL, t->cap - t->n, f, a);
    va_end(a);
    if (k >= 0 && t->n + (size_t)k < t->cap) { t->n += (size_t)k; return; }
    const size_t c = (t->cap ? t->cap * 2 : 65536) + (size_t)(k > 0 ? k : 0);
    char *s = k < 0 ? NULL : realloc(t->s, c);
    if (!s) { t->bad = 1; return; }
    t->s = s; t->cap = c;
  }
}
static void old_manifest(const char *root, char *o, size_t cap) { // (an earlier version kept it there, by the vault's place: that says nothing of whether it's still the same one)
  unsigned h = 2166136261u;
  for (const char *s = root; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  snprintf(o, cap, DIRP "/manifest-%08x.txt", h);
}
// (its first line: the folder's id in Drive, its name, and when that was)
static int synced_load(void) { // (1: an earlier version's, which may be about another vault)
  char old[200], name[90];
  char *t = state_read("synced"), *p = t;
  size_t n;
  const int before = !t;
  if (!t) { old_manifest(R.card.root, old, sizeof old); p = t = (char *)lv_read_all(old, NULL, &n); }
  if (!t) return 0;
  char *e = strchr(p, '\n');
  if (e) *e = 0;
  p[strcspn(p, "\r")] = 0;
  char *tab = strchr(p, '\t'), *when = tab ? strchr(tab + 1, '\t') : NULL;
  if (tab) *tab++ = 0;
  if (when) *when++ = 0;
  snprintf(name, sizeof name, "%s", tab ? tab : drv_sync_folder);
  if (!strcmp(name, drv_sync_folder) && strlen(p) < 80 && strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(p)) snprintf(R.root_id, sizeof R.root_id, "%s", p); // (else it's been made Untraceable since, or the other way round: that's another folder)
  R.ended = when ? atoll(when) : 0;
  R.fresh = (long long)time(NULL) - R.ended < 600;
  for (p = e ? e + 1 : NULL; p && *p && !R.oom; p = e ? e + 1 : NULL) {
    if ((e = strchr(p, '\n'))) *e = 0;
    char *c[5];
    int m = 0;
    c[m++] = p;
    for (char *s = p; *s && m < 5; s++) if (*s == '\t') { *s = 0; c[m++] = s + 1; }
    if (m == 2 && !strcmp(c[0], "/") && R.fresh) { new_dir(keep(&words, c[1]), NULL, NULL); continue; }
    if (m == 2 && !strcmp(c[0], "=")) { is_mine(c[1]); continue; }
    if (m == 2 && !strcmp(c[0], "-") && R.fresh) { it_went(c[1]); smap_set(&went, c[1], 0); continue; }
    if (m < 5 || !c[0][0] || !c[1][0] || strlen(c[4]) < 32) continue;
    c[4][32] = 0;
    const int l = list_of(c[0]);
    if (l >= 0) { snprintf(list_id[l], sizeof list_id[l], "%s", c[1]); continue; }
    const int k = ent(c[0]);
    if (k < 0) break;
    both_is(k, c[1], c[4], atoll(c[2]), atoll(c[3]));
    E[k].step = 1;
  }
  free(t);
  R.dirty = before;
  R.own_new = 1;
  return before;
}
static int ours_it_is(void) { // (most of what that says was here is here)
  int all = 0, found = 0;
  for (int k = 0; k < nE; k++) if (E[k].step) { all++; found += E[k].here && E[k].size == E[k].bsize; }
  return found * 2 >= all;
}
static int synced_save(int whole) { // (whole: this sync is over, all that was noted for it is as both have it now)
  Text t = {0};
  add(&t, "%s\t%s\t%lld\n", R.root_id, drv_sync_folder, whole ? (long long)time(NULL) : R.ended);
  for (int k = 0; k < LV_LISTS; k++) if (L[k].id[0]) add(&t, "%s\t%s\t0\t0\t%s\n", LV_LIST[k], L[k].id, L[k].md5);
  for (int k = 0; k < nK; k++) if (K[k].id[0] && K[k].name) add(&t, "/\t%s\n", K[k].id);
  for (int k = 0; k < put_by.cap; k++) if (put_by.k[k] && !put_by.v[k]) add(&t, "=\t%s\n", put_by.k[k]);
  for (int k = 0; k < went.cap; k++) if (went.k[k] && (went.v[k] || !whole)) add(&t, "-\t%s\n", went.k[k]);
  for (int k = 0; k < nE; k++) {
    const Ent *e = &E[k];
    if (e->both && (whole || !e->noted)) add(&t, "%s\t%s\t%lld\t%lld\t%s\n", e->path, e->bid, (long long)e->bsize, (long long)e->bmtime, e->bmd5);
  }
  const int r = t.bad ? no_mem() : state_write("synced", t.s, t.n);
  free(t.s);
  if (r == 0) { char old[200]; old_manifest(R.card.root, old, sizeof old); remove(old); R.dirty = 0; }
  R.saved = drv_now();
  return r;
}
static void state_sweep(int (*out)(const char *name, const char *u), const char *u) {
  char d[800], p[1100];
  snprintf(d, sizeof d, "%s/" STATE, R.card.root);
  const SceUID f = sceIoDopen(d);
  SceIoDirent e;
  while (f >= 0 && (memset(&e, 0, sizeof e), sceIoDread(f, &e)) > 0) if (e.d_name[0] != '.' && !SCE_S_ISDIR(e.d_stat.st_mode) && out(e.d_name, u)) { snprintf(p, sizeof p, "%s/%s", d, e.d_name); remove(p); }
  if (f >= 0) sceIoDclose(f);
}
// ---------- which vault goes with which folder in Drive ----------
// (folders.txt, a line each: the folder, the vault's place on this Vita, and when it was last in step. Another vault that has never
//  been synced isn't put together with that folder unasked)
#define FOLDERS DIRP "/folders.txt"
static struct { char folder[80], root[600], at[20]; } goes[4];
static int ngoes;
static pthread_mutex_t gomx = PTHREAD_MUTEX_INITIALIZER; // (those two)
void drv_folders_load(void) { // (once, as the app starts)
  char ln[720];
  ngoes = 0;
  drv_put_mend(FOLDERS ".part", FOLDERS);
  FILE *f = fopen(FOLDERS, "r");
  while (f && ngoes < 4 && fgets(ln, sizeof ln, f)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *root = strchr(ln, '\t'), *at = root ? strchr(root + 1, '\t') : NULL;
    if (!at) continue;
    *root++ = 0; *at++ = 0;
    snprintf(goes[ngoes].folder, sizeof goes->folder, "%s", ln);
    snprintf(goes[ngoes].root, sizeof goes->root, "%s", root);
    snprintf(goes[ngoes++].at, sizeof goes->at, "%.19s", at);
  }
  if (f) fclose(f);
}
int drive_goes_with(const char *folder, char *root, size_t cap, char at[20]) {
  int is = 0;
  root[0] = at[0] = 0;
  pthread_mutex_lock(&gomx);
  for (int k = 0; k < ngoes; k++) if (!strcmp(goes[k].folder, folder)) { is = 1; snprintf(root, cap, "%s", goes[k].root); memcpy(at, goes[k].at, sizeof goes->at); }
  pthread_mutex_unlock(&gomx);
  return is;
}
static void folder_is_ours(void) { // (in step, now)
  pthread_mutex_lock(&gomx);
  int k = 0;
  while (k < ngoes && strcmp(goes[k].folder, drv_sync_folder)) k++;
  if (k == 4) k = 0;
  if (k == ngoes) ngoes++;
  snprintf(goes[k].folder, sizeof goes->folder, "%s", drv_sync_folder);
  snprintf(goes[k].root, sizeof goes->root, "%s", R.card.root);
  drv_clock(goes[k].at);
  FILE *f = fopen(FOLDERS ".part", "w");
  int ok = f != NULL;
  for (int i = 0; ok && i < ngoes; i++) ok = fprintf(f, "%s\t%s\t%s\n", goes[i].folder, goes[i].root, goes[i].at) > 0;
  pthread_mutex_unlock(&gomx);
  if (f) ok &= fclose(f) == 0;
  if (ok) drv_put_over(FOLDERS ".part", FOLDERS); else if (f) remove(FOLDERS ".part");
}
static int of_lists(const char *name, const char *u) { (void)u; return !strcmp(name, "note") || ((name[0] == 'l' || name[0] == 'r') && name[2] == '-'); }
static int is_part(const char *name, const char *u) { (void)u; return strlen(name) == 32 || name[0] == 'p' || (!strncmp(name, "up", 2) && name[2] != 's'); }
// (nothing's known of what both had: nothing is deleted anywhere this time. all: it's another folder, else its files are the same ones still)
static void forget(int all) {
  LOG("drive: what both had is forgotten (%s)\n", all ? "another folder" : "its lists are gone");
  for (int k = 0; k < nE; k++) { E[k].step = 0; if (all || !E[k].here || !E[k].there) E[k].both = E[k].noted = 0; }
  R.first = R.own_new = 1;
  state_sweep(of_lists, NULL);
}

// ---------- the ids noted for what goes up ----------
// (a line for each: path, id, size and time; and, once it's begun, a big one's session: "\t" id, session. "/" id: the folder
//  of the vault that they're about; "//" id: the one that this device has made for it, a moment ago)
typedef struct { const char *path, *id, *session; int64_t size, mtime; } Up;
static Up *U;
static int nU, capU;
static SMap ups; // (by path)
static char up_root[80], root_ours[80];
static SMap elsewhere; // (what this device had in another folder than the one that's the vault's now, by id)
static int up_put(const char *path, const char *id, int64_t size, int64_t mtime) {
  int k = smap_get(&ups, path);
  if (k < 0) {
    if (nU == capU) { const int c = capU ? capU * 2 : 64; Up *u = realloc(U, (size_t)c * sizeof *u); if (!u) return no_mem(); U = u; capU = c; }
    const char *p = keep(&words, path);
    if (!p || smap_put(&ups, p, nU) != 0) return no_mem();
    U[nU] = (Up){.path = p};
    k = nU++;
  }
  if (!U[k].id || strcmp(U[k].id, id)) { U[k].session = NULL; U[k].id = keep(&words, id); }
  if (U[k].size != size || U[k].mtime != mtime) U[k].session = NULL;
  U[k].size = size; U[k].mtime = mtime;
  return U[k].id ? k : no_mem();
}
static void ups_load(void) {
  char *t = state_read("ups"), *e;
  for (char *p = t; p && *p && !R.oom; p = e ? e + 1 : NULL) {
    if ((e = strchr(p, '\n'))) *e = 0;
    char *c[4];
    int m = 0;
    c[m++] = p;
    for (char *s = p; *s && m < 4; s++) if (*s == '\t') { *s = 0; c[m++] = s + 1; }
    if (m == 4 && c[0][0] == '/') { snprintf(c[0][1] ? root_ours : up_root, sizeof up_root, "%s", c[1]); continue; }
    if (m == 4 && c[0][0]) { up_put(c[0], c[1], atoll(c[2]), atoll(c[3])); const int l = list_of(c[0]); if (l >= 0) snprintf(list_id[l], sizeof list_id[l], "%s", c[1]); }
    else if (m == 3 && !c[0][0]) for (int k = nU - 1; k >= 0; k--) if (U[k].id && !strcmp(U[k].id, c[1])) { U[k].session = c[2][0] ? keep(&words, c[2]) : NULL; break; }
  }
  free(t);
}
static int ups_write(const char *line) { // (one more line, or all of them)
  if (line) {
    char p[800];
    state_path("ups", p, sizeof p);
    if (lv_append(p, key_of(), line, strlen(line)) == 0) return 0;
  }
  Text t = {0};
  add(&t, "/\t%s\t0\t0\n", R.root_id);
  if (root_ours[0]) add(&t, "//\t%s\t0\t0\n", root_ours);
  for (int k = 0; k < nU; k++) {
    add(&t, "%s\t%s\t%lld\t%lld\n", U[k].path, U[k].id, (long long)U[k].size, (long long)U[k].mtime);
    if (U[k].session) add(&t, "\t%s\t%s\n", U[k].id, U[k].session);
  }
  const int r = t.bad ? no_mem() : nU || root_ours[0] ? state_write("ups", t.s, t.n) : (state_drop("ups"), 0);
  free(t.s);
  return r;
}
static void ups_none(void) { // (they're about another folder)
  for (int k = 0; k < nU; k++) smap_put(&elsewhere, U[k].id, 1);
  for (int k = 0; k < LV_LISTS; k++) if (smap_get(&ups, LV_LIST[k]) >= 0) list_id[k][0] = 0;
  nU = 0;
  smap_free(&ups);
  ups = (SMap)SMAP_OF(0);
  state_drop("ups");
}
static void session_noted(void *u, const char *session) {
  const int k = *(const int *)u;
  char line[1700];
  U[k].session = session[0] ? keep(&words, session) : NULL;
  snprintf(line, sizeof line, "\t%s\t%s\n", U[k].id, session);
  ups_write(line);
}

// ---------- Drive's files ----------
typedef struct { const char *id, *name, *parent, *path; char md5[33]; int64_t size; uint8_t folder, done; } Node;
static Node *N;
static int nN, capN;
static Block *nwords; // (theirs: only until they're in the table)
typedef struct { const char *path, *id; } Dir;
static Dir *D;
static int nD, capD;
static SMap by_dir = SMAP_OF(1);
static char apps[8][80]; // (the "_app" folders: two devices may have made one each at the same moment)
static int napps;
static void app_put(const char *id) { for (int k = 0; k < napps; k++) if (!strcmp(apps[k], id)) return; if (napps < 8) snprintf(apps[napps++], sizeof apps[0], "%s", id); }
static struct { const char *path, *id; } D2[16]; // (folders with the path of another one that counts)
static int nD2;
static int dir_put(const char *path, const char *id) { // (of two folders with one path the one with the smaller id, as on the PC)
  const int k = smap_get(&by_dir, path);
  const char *i = folder(id);
  if (!i) return -1;
  if (k >= 0) {
    const char *was = D[k].id;
    const int less = strcmp(id, was);
    if (!was[0] || less < 0) D[k].id = i;
    if (was[0] && less && nD2 < 16) { D2[nD2].path = D[k].path; D2[nD2++].id = less < 0 ? was : i; }
    return 0;
  }
  if (nD == capD) { const int c = capD ? capD * 2 : 64; Dir *d = realloc(D, (size_t)c * sizeof *d); if (!d) return no_mem(); D = d; capD = c; }
  const char *p = keep(&words, path);
  if (!p || smap_put(&by_dir, p, nD) != 0) return no_mem();
  D[nD++] = (Dir){p, i};
  return 0;
}
static const char *dir_id(const char *dir) { if (!dir[0]) return R.root_id; const int k = smap_get(&by_dir, dir); return k >= 0 ? D[k].id : ""; }
static const char *dir_for(const char *path, const char **why) { // (the id of the folder that this file goes into, made if there's none. NULL: it couldn't be)
  char dir[900], up[80], made[80];
  snprintf(dir, sizeof dir, "%.*s", (int)(name_of(path) - path), path);
  if (dir[0]) dir[strlen(dir) - 1] = 0;
  const char *id = dir_id(dir);
  if (id[0]) return id;
  if (!(id = dir_for(dir, why))) return NULL;
  snprintf(up, sizeof up, "%s", id);
  // (there's a place for it before it's made: one made and then not remembered would be made again, beside it)
  if (dir_put(dir, "") != 0 || drv_make_folder(name_of(dir), up, made, sizeof made, why) != 0 || dir_put(dir, made) != 0) return NULL;
  if (!strcmp(dir, "_app")) app_put(made);
  new_dir(keep(&words, made), keep(&words, name_of(dir)), keep(&words, up));
  return dir_id(dir);
}
static int node_in(void *u, const DrvFile *f) {
  (void)u;
  if (strchr(f->name, '/')) return 0;
  if (nN == capN) { const int c = capN ? capN * 2 : 1024; Node *n = realloc(N, (size_t)c * sizeof *n); if (!n) return no_mem(), 1; N = n; capN = c; }
  Node n = {.size = f->size, .folder = !strcmp(f->mime, FOLDER_MIME)};
  n.parent = nN && !strcmp(N[nN - 1].parent, f->parent) ? N[nN - 1].parent : keep(&nwords, f->parent);
  n.id = keep(&nwords, f->id); n.name = keep(&nwords, f->name);
  if (!n.parent || !n.id || !n.name) return no_mem(), 1;
  snprintf(n.md5, sizeof n.md5, "%.32s", f->md5);
  N[nN++] = n;
  return 0;
}
static int listed(void) { // (all that this key's project has there. 0, or -1)
  const char *why = NULL;
  nN = 0;
  if (drv_list(NULL, node_in, NULL, &why) == 0 && !R.oom) return 0;
  if (!R.oom) { trouble(why); because(why); }
  return -1;
}
static int dirs_new(SMap *ids) { // (those that it doesn't tell of are put into the list. 0, or -1)
  for (int k = 0; k < nK; k++) {
    if (!K[k].id[0] || smap_get(ids, K[k].id) >= 0) { if (!K[k].name) K[k].id = ""; continue; }
    DrvFile *f = calloc(1, sizeof *f);
    const char *why = NULL;
    if (!f) return no_mem();
    int is = 0;
    if (!K[k].name && (is = drv_about(K[k].id, f, &why)) == 0) { K[k].name = keep(&words, f->name); K[k].parent = keep(&words, f->parent); }
    if (is < 0) { trouble(why); because(why); free(f); return -1; }
    if (is > 0 || !K[k].name || !K[k].parent) K[k].id = "";
    else {
      snprintf(f->id, sizeof f->id, "%s", K[k].id); snprintf(f->name, sizeof f->name, "%s", K[k].name);
      snprintf(f->parent, sizeof f->parent, "%s", K[k].parent); snprintf(f->mime, sizeof f->mime, "%s", FOLDER_MIME);
      f->md5[0] = 0;
      if (node_in(NULL, f) == 0 && smap_put(ids, N[nN - 1].id, nN - 1) != 0) no_mem();
    }
    free(f);
  }
  return R.oom ? -1 : 0;
}
// (One page of that list may be older than the next: a file's in it, and its folder isn't. The folder's asked about by itself then, and
//  the file isn't taken for one that lies outside of the vault. 0, or -1)
static int dirs_told(SMap *ids) {
  const int root = smap_get(ids, R.root_id);
  const char *out = root >= 0 ? N[root].parent : ""; // (My Drive: it's in no list)
  for (int k = 0, asked = 0; k < nN && asked < 100 && !ended(); k++) {
    const char *up = N[k].parent, *why = NULL;
    if (!up[0] || !strcmp(up, R.root_id) || !strcmp(up, out) || smap_get(ids, up) >= 0) continue;
    DrvFile *f = calloc(1, sizeof *f);
    if (!f) return no_mem();
    const int is = drv_about(up, f, &why);
    asked++;
    if (is < 0) { trouble(why); because(why); free(f); return -1; }
    if (is > 0 || strcmp(f->mime, FOLDER_MIME) || strchr(f->name, '/')) { memset(f, 0, sizeof *f); snprintf(f->id, sizeof f->id, "%s", up); } // (it does lie outside: no path)
    if (node_in(NULL, f) == 0 && smap_put(ids, N[nN - 1].id, nN - 1) != 0) no_mem();
    free(f);
  }
  return R.oom ? -1 : 0;
}
static const char *node_path(const SMap *ids, int k, int depth) { // (NULL: it isn't below the vault's folder)
  Node *n = &N[k];
  if (n->done || depth > 40) return n->path;
  n->done = 1;
  if (!strcmp(n->parent, R.root_id)) return n->path = n->name;
  const int up = smap_get(ids, n->parent);
  const char *dir = up >= 0 ? node_path(ids, up, depth + 1) : NULL;
  if (!dir || strlen(dir) + strlen(n->name) > 1700) return NULL;
  char p[1800];
  snprintf(p, sizeof p, "%s/%s", dir, n->name);
  if (!(n->path = keep(&nwords, p))) no_mem();
  return n->path;
}
static int node_of(const char *id, const char *path) { // (one that the list doesn't tell of: put into it, if it's there. Which it is there, or -1)
  DrvFile *f = malloc(sizeof *f);
  const char *why = NULL;
  int at = -1;
  if (!f) { no_mem(); return -1; }
  const int is = drv_about(id, f, &why);
  if (is < 0) trouble(why);
  if (is == 0 && f->md5[0] && !strcmp(f->name, name_of(path)) && node_in(NULL, f) == 0) N[at = nN - 1].path = path;
  free(f);
  return at;
}
static const char *ours5(int k);
static void sent_before(int e, const Up *x, const char *id, const char *md5, int64_t size) { // (is it as it was sent? Else another device has changed it since: ours isn't the later one)
  const int is = size == x->size && (size > SMALL || !E[e].here || E[e].size != x->size || E[e].mtime != x->mtime || !strcmp(ours5(e), md5));
  both_is(e, id, is ? md5 : "", x->size, x->mtime);
  E[e].noted = 1;
}
// (What got there by a sync that broke off before the lists did: no list has it yet. It's known by the id that was noted before it went)
static void nodes_ours(void) {
  SMap ids = SMAP_OF(0), had = SMAP_OF(0);
  int bad = !nU || smap_init(&ids, nU, 0) != 0 || smap_init(&had, nE, 0) != 0;
  for (int k = 0; !bad && k < nU; k++) bad |= smap_put(&ids, U[k].id, k) != 0;
  for (int k = 0; !bad && k < nE; k++) if (E[k].both) bad |= smap_put(&had, E[k].bid, k) != 0;
  for (int k = 0; !bad && k < nN; k++) {
    const int u = N[k].md5[0] && N[k].path ? smap_get(&ids, N[k].id) : -1;
    if (u < 0 || !ok_path(N[k].path) || list_of(N[k].path) >= 0 || smap_get(&had, N[k].id) >= 0) continue;
    const int e = ent(N[k].path);
    if (e < 0) break;
    if (E[e].both) continue;
    sent_before(e, &U[u], N[k].id, N[k].md5, N[k].size);
  }
  if (bad && nU) no_mem();
  // (one that's been deleted here since, and that Drive's list doesn't tell of yet: is it there? No other device would ever know)
  smap_free(&ids);
  ids = (SMap)SMAP_OF(0);
  int asked = 0;
  bad = R.oom;
  for (int k = 0; !bad && (nU || R.fresh) && k < nN; k++) if (smap_put(&ids, N[k].id, k) != 0) { no_mem(); bad = 1; }
  for (int k = 0; !bad && k < nU && asked < 50 && !ended(); k++) {
    const int e = list_of(U[k].path) < 0 && smap_get(&ids, U[k].id) < 0 ? ent(U[k].path) : -1;
    if (e < 0 || E[e].here || E[e].both) continue;
    asked++;
    const int at = node_of(U[k].id, E[e].path);
    if (at < 0) continue;
    sent_before(e, &U[k], U[k].id, N[at].md5, N[at].size);
  }
  for (int k = 0; !bad && R.fresh && k < nE && asked < 50 && !ended(); k++) if (E[k].both && !E[k].here && E[k].step && smap_get(&ids, E[k].bid) < 0) { asked++; node_of(E[k].bid, E[k].path); }
  smap_free(&ids); smap_free(&had);
}
static int root_twin(void) { // (another folder with that name beside this one: two devices have made one each at the same moment)
  const char *up = NULL;
  for (int k = 0; k < nN && !up; k++) if (!strcmp(N[k].id, R.root_id)) up = N[k].parent;
  for (int k = 0; up && k < nN; k++) if (N[k].folder && strcmp(N[k].id, R.root_id) && !strcmp(N[k].parent, up) && !strcmp(N[k].name, drv_sync_folder)) return 1;
  return 0;
}
// (Of two with one path, which two devices have sent at the same moment, the one with the smaller id counts, on every device as on
//  the PC; the others are kept in T. first: the lists are as this says, and what's noted is looked for.
//  Drive's list may be a moment old: what has gone up since the sync began is there, under the name it was given, whatever that says)
static void twin_put(int k, const char *id, const char *md5) {
  if (nT == capT) { const int c = capT ? capT * 2 : 16; Twin *t = realloc(T, (size_t)c * sizeof *t); if (!t) return; T = t; capT = c; } // (it's only tidying up)
  Twin *t = &T[nT++];
  *t = (Twin){.k = k, .had = k >= 0 && E[k].both && !strcmp(md5, E[k].bmd5)};
  snprintf(t->id, sizeof t->id, "%s", id); snprintf(t->md5, sizeof t->md5, "%s", md5);
}
static int nodes_in(int first) {
  SMap ids = SMAP_OF(0), mine = SMAP_OF(0);
  if (smap_init(&ids, nN, 0) != 0) return no_mem();
  for (int k = 0; k < nN; k++) if (smap_put(&ids, N[k].id, k) != 0) no_mem();
  if (!R.oom && (dirs_new(&ids) != 0 || dirs_told(&ids) != 0)) { smap_free(&ids); return -1; }
  for (int k = 0; k < nN && !R.oom; k++) node_path(&ids, k, 0);
  if (first && !R.oom) nodes_ours();
  for (int k = 0; k < nE; k++) {
    E[k].twin = 0;
    if (!E[k].sent || !E[k].there) there_not(k); else if (smap_put(&mine, E[k].id, k) != 0) no_mem();
  }
  smap_free(&by_dir);
  by_dir.paths = 1;
  nD = napps = nD2 = 0;
  int lists_two = 0;
  for (int j = 0; j < nT; j++) if (T[j].k < 0 && !first) T[lists_two++] = T[j];
  nT = lists_two;
  if (first) memset(L, 0, sizeof L);
  const char *lid[LV_LISTS] = {0};
  int late = 0;
  memset(at5, 0, sizeof at5);
  for (int k = 0; k < nN && !R.oom; k++) {
    const char *p = N[k].path;
    if (!p || !ok_path(p)) continue;
    if (N[k].folder) { dir_put(p, N[k].id); if (!strcasecmp(p, "_app")) app_put(N[k].id); continue; }
    if (!N[k].md5[0]) continue; // (a document of Google's own)
    if (went.n && smap_get(&went, N[k].id) >= 0) { // (told of still, though it went? Or did someone fetch it out of Drive's trash?)
      DrvFile *f = malloc(sizeof *f);
      const char *why = NULL;
      if (!f) { no_mem(); break; }
      const int is = late++ < 50 ? drv_about(N[k].id, f, &why) : 1;
      free(f);
      if (is != 0) { smap_set(&went, N[k].id, 1); continue; }
    }
    const int l = list_of(p);
    if (l >= 0) {
      const int is = !L[l].id[0] || strcmp(N[k].id, L[l].id) < 0;
      if (!lid[l] || strcmp(N[k].id, lid[l]) < 0) { lid[l] = N[k].id; strcpy(at5[l], N[k].md5); }
      if (!first) continue;
      if (L[l].id[0]) twin_put(-1 - l, is ? L[l].id : N[k].id, is ? L[l].md5 : N[k].md5);
      if (is) { snprintf(L[l].id, sizeof L[l].id, "%s", N[k].id); strcpy(L[l].md5, N[k].md5); }
      continue;
    }
    const int e = ent(p), m = smap_get(&mine, N[k].id);
    if (e < 0) break;
    if (m >= 0 && m != e) continue;
    if (E[e].there) {
      const int is = strcmp(N[k].id, E[e].id);
      if (!is) continue; // (sent since: the list may tell of what it was before)
      twin_put(e, is < 0 ? E[e].id : N[k].id, is < 0 ? E[e].md5 : N[k].md5);
      if (is > 0) continue;
    }
    there_is(e, N[k].id, N[k].parent, N[k].md5, N[k].size);
  }
  // (another file counts now than the one that this device last had there: is that one still there, beside it, and only not told of yet?)
  for (int k = 0, asked = 0; k < nE && asked < 50 && !ended(); k++) {
    if (!E[k].here || !E[k].both || !E[k].there || !E[k].bid[0] || !strcmp(E[k].id, E[k].bid) || smap_get(&ids, E[k].bid) >= 0) continue;
    int told = 0;
    for (int j = 0; j < nT && !told; j++) told = !strcmp(T[j].id, E[k].bid);
    if (told) continue;
    DrvFile *f = malloc(sizeof *f);
    const char *why = NULL;
    if (!f) { no_mem(); break; }
    asked++;
    const int is = drv_about(E[k].bid, f, &why);
    if (is < 0) trouble(why);
    if (is == 0 && f->md5[0] && !strcasecmp(f->name, name_of(E[k].path))) twin_put(k, E[k].bid, f->md5);
    free(f);
  }
  for (int j = 0; j < nT; j++) {
    if (T[j].k >= 0 && E[T[j].k].both && !strcmp(E[T[j].k].bid, T[j].id)) { E[T[j].k].twin = 1; is_mine(T[j].id); }
    T[j].mine = smap_get(&put_by, T[j].id) == 0;
  }
  if (put_by.n) for (int k = 0; k < nE; k++) if (E[k].there) smap_set(&put_by, E[k].id, 1); // (the other one went: it's the one now)
  smap_free(&ids);
  smap_free(&mine);
  R.lists_known = first;
  free(N);
  N = NULL; nN = capN = 0;
  let_go(&nwords);
  return R.oom ? -1 : 0;
}
static int there_anew(void) { return listed() == 0 ? nodes_in(0) : -1; }
static int in_app(const char *id) { for (int k = 0; k < napps; k++) if (!strcmp(apps[k], id)) return 1; return 0; }
static int list_there(int k, const DrvFile *f) { return !strcasecmp(name_of(LV_LIST[k]), f->name) && (is_app(LV_LIST[k]) ? in_app(f->parent) : !strcmp(f->parent, R.root_id)); }
static int list_in(void *u, const DrvFile *f) {
  (void)u;
  for (int k = 0; k < LV_LISTS; k++) if (list_there(k, f) && (!L[k].id[0] || strcmp(f->id, L[k].id) < 0)) { snprintf(L[k].id, sizeof L[k].id, "%s", f->id); snprintf(L[k].md5, sizeof L[k].md5, "%.32s", f->md5); }
  return 0;
}
static int list_about(int k, const char **why) { // (what Drive says of that one itself: a list of files may tell of it as it was a moment ago. 0, or -1)
  DrvFile *f = malloc(sizeof *f);
  if (!f) return no_mem();
  const int is = drv_about(list_id[k], f, why);
  memset(&L[k], 0, sizeof L[k]);
  if (is == 0 && list_there(k, f)) { snprintf(L[k].id, sizeof L[k].id, "%s", f->id); snprintf(L[k].md5, sizeof L[k].md5, "%.32s", f->md5); }
  if (is >= 0 && !L[k].id[0]) list_id[k][0] = 0;
  free(f);
  return is < 0 ? -1 : 0;
}
// Which file that list is: of the one that Drive's list of files tells of (L), and of the one that's known already, which that
// may not tell of yet, the one with the smaller id. sure: asked about in any case. 0, or -1
static int list_which(int k, int sure, const char **why) {
  char id[80], md5[33];
  strcpy(id, L[k].id); strcpy(md5, L[k].md5);
  if (list_id[k][0] && (!id[0] || strcmp(list_id[k], id) < 0)) {
    if (list_about(k, why) != 0) return -1;
    if (L[k].id[0]) return 0;
    sure = 1;
  }
  if (id[0] && strcmp(list_id[k], id) > 0) is_mine(list_id[k]); // (another one counts now: this one's to go, even if Drive's list doesn't tell of it yet)
  strcpy(list_id[k], id);
  if (id[0] && (sure || strcmp(md5, at5[k]))) return list_about(k, why);
  return 0;
}
// The five lists' versions in Drive this moment. If they aren't those that its files were looked at with, another device has
// been at it: the files are looked at anew then, after it. (Each that seems to have changed or to be gone is asked about by
// itself; and all of them before ours go over them.) 0, or -1
static int lists_now(void) {
  const int sure = R.sending, known = R.lists_known;
  R.sending = R.lists_known = 0;
  if (known && !sure) return 0;
  for (int go = 0; go < 30 && !ended(); go++) {
    if (go) drv_rest(go < 3 ? 400 : 1000); // (its list of files is a moment behind the files themselves, or another device is at it)
    char q[1500];
    const char *why = NULL;
    int n = snprintf(q, sizeof q, "('%s' in parents", R.root_id), same = 1, bad = 0;
    for (int k = 0; k < napps; k++) n += snprintf(q + n, sizeof q - (size_t)n, " or '%s' in parents", apps[k]);
    n += snprintf(q + n, sizeof q - (size_t)n, ") and trashed = false and (");
    for (int k = 0; k < LV_LISTS; k++) n += snprintf(q + n, sizeof q - (size_t)n, "%sname = '%s'", k ? " or " : "", name_of(LV_LIST[k]));
    snprintf(q + n, sizeof q - (size_t)n, ")");
    memset(L, 0, sizeof L);
    bad = drv_list(q, list_in, NULL, &why) != 0;
    for (int k = 0; k < LV_LISTS && !bad; k++) {
      bad = list_which(k, sure, &why) != 0;
      same &= !strcmp(at5[k], L[k].md5);
    }
    if (bad) { if (!R.oom) { trouble(why); because(why); } return -1; }
    if (same) return 0;
    LOG("drive: the lists there have changed: all looked at again\n");
    if (there_anew() != 0) return -1;
  }
  because("Another device is syncing right now. Try again in a minute");
  return -1;
}

// ---------- what's asked about a file ----------
// (The app saves, deletes and edits while a sync's at it. What it has let go of since, and what's new since, is looked for on
//  the card itself; all else is as it was when the card was looked through)
static int may_be_new(const char *rel) { int helper; const long n = lv_file_number(rel, &helper); return n > 0 && n >= R.new_from; }
static int here_now(int k) {
  if (E[k].here ? E[k].seen != lv_trashed : !R.taking && may_be_new(E[k].path)) look(k);
  return E[k].here;
}
static int find(const char *rel) { const int k = smap_get(&by_path, rel); return k < 0 && !R.taking && may_be_new(rel) ? ent(rel) : k; }
static void unread(int k) { // (what's to be done with an item hangs on it)
  char t[200];
  snprintf(t, sizeof t, "%.120s couldn't be read from the memory card. Nothing was changed", E[k].path);
  R.unread = 1;
  if (!drv_cancel) because(t);
}
static int known(void *u, const char *rel, const char *uid) { // (LvFoldIn.file)
  (void)u;
  const int k = find(rel);
  const long n = uid ? strtol(uid, NULL, 10) : 0;
  int b = 0;
#define IS(e) ((here_now(e) ? FOLD_HERE : 0) | (E[e].there ? FOLD_THERE : 0) | (E[e].step ? FOLD_STEP : 0))
  if (k >= 0) {
    b = IS(k);
    if (E[k].here && E[k].there && !E[k].step && !same_in_both(k)) { b |= FOLD_OTHER; if (E[k].size == E[k].tsize && !E[k].own5[0]) unread(k); }
  }
  if (n > 0) OWN_EACH(j, n) { const int e = own[j].e; b |= IS(e); if (E[e].there && !E[e].here && !E[e].step) b |= FOLD_OTHER; }
#undef IS
  return b;
}
static int found(const char *rel, const char *uid) { // (an item's own file where it really is here. -1: it isn't)
  const int k = find(rel);
  if (k >= 0 && here_now(k)) return k;
  const long n = uid ? strtol(uid, NULL, 10) : 0;
  int any = -1;
  if (n > 0) OWN_EACH(j, n) { // (the one with its name, in another folder; else whichever has its number)
    const int e = own[j].e;
    if (!here_now(e)) continue;
    if (!strcasecmp(name_of(E[e].path), name_of(rel))) return e;
    if (any < 0) any = e;
  }
  return any;
}
static const char *where(void *u, const char *rel, const char *uid, long long *bytes) {
  (void)u;
  const int k = found(rel, uid);
  if (k >= 0 && bytes) *bytes = E[k].size;
  return k >= 0 ? E[k].path : NULL;
}
static int on_either(void *u, const char *rel) { // (1: at that place; 2: one with that name is in another folder: its category was changed)
  (void)u;
  int helper;
  const int k = find(rel);
  if (k >= 0 && (E[k].there || here_now(k))) return 1;
  const long n = lv_file_number(rel, &helper);
  if (n > 0 && !helper) OWN_EACH(j, n) { const int e = own[j].e; if (!strcasecmp(name_of(E[e].path), name_of(rel)) && (E[e].there || here_now(e))) return 2; }
  return 0;
}
static int in_use(const char *path) { return drive_host && drive_host->in_use && drive_host->in_use(drive_host->u, path); }
static int open_now(void) { // (the vault's open in the app)
  if (!drive_host) return 0;
  const int is = drive_host->hold(drive_host->u, 1);
  drive_host->hold(drive_host->u, 0);
  return is;
}
typedef struct { const char *rel, *text; } Brought;
static int brought_in(void *a, LvVault *v) { (void)v; const Brought *b = a; drive_host->brought(drive_host->u, b->rel, b->text); return 1; }
static int brought(const char *rel, const char *text) { // (the open vault is told. 1: it's taken it in)
  Brought b = {rel, text};
  return drive_host && drive_host->brought && drive_host->step(drive_host->u, brought_in, &b) == 0;
}

// ---------- files that came, told a few at a time ----------
static struct { char *rel[64]; long long bytes[64]; int n; uint64_t at; } C;
static void came_now(void) { if (C.n) lv_card_came(&R.card, C.rel, C.bytes, C.n); C.n = 0; C.at = drv_now(); }
static void came(int k) {
  int helper;
  if (!strcmp(E[k].path, LV_STORAGE) || !strcmp(E[k].path, LV_SETTINGS)) { // (what an open vault goes by: it's told what's in it now)
    char p[1500];
    size_t n = 0;
    full_path(k, p, sizeof p);
    uint8_t *b = lv_read_all(p, key_of(), &n);
    if (b) brought(E[k].path, (const char *)b);
    free(b);
    return;
  }
  if (!lv_file_number(E[k].path, &helper) && strncmp(E[k].path, "_app/thumbs/", 12)) return;
  C.rel[C.n] = (char *)E[k].path; C.bytes[C.n++] = E[k].size;
  if (C.n == 64 || drv_now() - C.at > 500000) came_now();
}

// ---------- one file, whichever way ----------
#define SPARE (32ll * 1024 * 1024) // (this much of the card stays free)
static int in_place(int k, const char *part, const char *md5, const char **why) { // (it's come: where it belongs. 0, or -1)
  char full[1500], old[1520];
  struct stat st;
  const Ent was = E[k];
  const int is = look(k);
  full_path(k, full, sizeof full);
  if (is < 0) { *why = "The card couldn't be read"; return -1; }
  if (is != was.here || (is && (E[k].size != was.size || E[k].mtime != was.mtime))) { remove(part); return 0; } // (another one's here since: the next sync sees to it)
  if (is && in_use(full)) { *why = "It's open right now"; return -1; }
  folders_for(full);
  snprintf(old, sizeof old, "%s" ASIDE, full);
  if (is) { remove(old); rename(full, old); }
  if (rename(part, full) != 0) { if (is) rename(old, full); *why = "It couldn't be put in its place on the card"; return -1; }
  if (is) remove(old);
  if (stat(full, &st) != 0) { *why = "The card couldn't be read"; return -1; }
  if (R.room >= 0) R.room -= st.st_size - (is ? was.size : 0);
  here_is(k, st.st_size, ms_of(&st));
  snprintf(E[k].own5, sizeof E[k].own5, "%s", md5);
  both_is(k, E[k].id, md5, E[k].size, E[k].mtime);
  drive.down++;
  came(k);
  return 0;
}
static int down(int k, const char **why) {
  char part[800], md5[33];
  if (!E[k].there) return 0;
  state_path(E[k].md5, part, sizeof part);
  folders_for(part);
  strcpy(md5, E[k].md5);
  const int r = drv_down(E[k].id, part, E[k].tsize, md5, why);
  if (r == 1) { there_not(k); return 0; } // (gone there meanwhile)
  if (r != 0 || in_place(k, part, md5, why) != 0) return -1;
  strcpy(E[k].md5, md5);
  E[k].tsize = E[k].size;
  return 0;
}
static void sent(int k, const char *id, const char *dir, const char *md5, int64_t size, int64_t mtime) {
  there_is(k, id, dir, md5, size);
  both_is(k, id, md5, size, mtime);
  const int n = smap_get(&ups, E[k].path);
  E[k].noted = n >= 0 && !strcmp(U[n].id, id);
  E[k].sent = 1;
  drive.up++;
}
static int kept_beside(int k, const char **why) { // (Drive's version of a file comes beside ours. 0; 1: it's gone there meanwhile; -1)
  char full[1500], c[1560], part[800], md5[33], was[33];
  struct stat st;
  full_path(k, full, sizeof full);
  const char *dot = strrchr(full, '.');
  if (!dot || dot < name_of(full) + 1) dot = full + strlen(full);
  for (int n = 1; n < 100; n++) { // (one that's been kept before stays too)
    if (n < 2) snprintf(c, sizeof c, "%.*s" CONFLICT ")%s", (int)(dot - full), full, dot); else snprintf(c, sizeof c, "%.*s" CONFLICT " %d)%s", (int)(dot - full), full, n, dot);
    if (stat(c, &st) != 0) break;
    if (st.st_size == E[k].tsize && lv_md5_file(c, was, &drv_cancel) == 0 && !strcmp(was, E[k].md5)) return 0; // (that's it)
  }
  state_path(E[k].md5, part, sizeof part);
  folders_for(part);
  strcpy(md5, E[k].md5);
  const int r = drv_down(E[k].id, part, E[k].tsize, md5, why);
  if (r != 0) return r;
  remove(c);
  if (rename(part, c) != 0) { *why = "It couldn't be put in its place on the card"; return -1; }
  drive.conflicts++;
  return 0;
}
static int places(int k, const char **why);
// (Ours is to go over one that's there: is that still the one we know? Another device may have sent another a moment ago, and Drive's
//  list not told of it yet. 1: ours goes; 0: there's nothing to send any more; -1)
static int over_it(int k, const char **why) {
  DrvFile *f = malloc(sizeof *f);
  if (!f) return no_mem();
  const int is = drv_about(E[k].id, f, why), same = is == 0 && !strcmp(f->md5, E[k].md5), here = is == 0 && !strcmp(f->name, name_of(E[k].path));
  if (is == 0 && here && !same) there_is(k, f->id, f->parent, f->md5, f->size);
  free(f);
  if (is < 0) return -1;
  if (!here) { there_not(k); both_not(k); return 1; } // (gone since, or it has another name)
  if (same) return 1;
  if (same_in_both(k)) { both_is(k, E[k].id, E[k].md5, E[k].size, E[k].mtime); return 0; }
  if (!strcmp(E[k].path, LV_RESUME)) return places(k, why);
  if (is_app(E[k].path)) return down(k, why);
  int helper;
  if (lv_file_number(E[k].path, &helper)) return 0; // (an item's: each keeps its own)
  const int r = kept_beside(k, why);
  return r < 0 ? -1 : 1;
}
static int up(int k, const char **why) {
  char full[1500];
  const int is = look(k);
  if (is < 0) { *why = "The card couldn't be read"; return -1; }
  if (!is) return 0; // (the app has let go of it meanwhile)
  if (E[k].there) { const int go = over_it(k, why); if (go <= 0) return go; }
  const char *dir = dir_for(E[k].path, why);
  if (!dir) return -1;
  full_path(k, full, sizeof full);
  int n = E[k].there ? -1 : smap_get(&ups, E[k].path);
  if (!E[k].there && (n < 0 || U[n].size != E[k].size || U[n].mtime != E[k].mtime)) { // (it's another file now than when its id was noted)
    char id[80] = "";
    if (n >= 0) snprintf(id, sizeof id, "%s", U[n].id); else drv_new_id(id, sizeof id);
    if (id[0]) { if ((n = up_put(E[k].path, id, E[k].size, E[k].mtime)) < 0 || ups_write(NULL) != 0) { *why = "The memory card can't be written to"; return -1; } }
  }
  const int64_t mtime = E[k].mtime;
  int r;
  DrvUp f = {.path = full, .name = name_of(E[k].path), .parent = dir, .there = E[k].there, .size = E[k].size, .noted = n >= 0 ? session_noted : NULL, .u = &n};
  snprintf(f.id, sizeof f.id, "%s", E[k].there ? E[k].id : n >= 0 ? U[n].id : "");
  if (n >= 0 && U[n].session) snprintf(f.session, sizeof f.session, "%s", U[n].session);
  if ((r = drv_up(&f, why)) != 0 && !E[k].there && *why && !strcmp(*why, NOT_KEPT) && drv_new_id(f.id, sizeof f.id) == 0) { // (that id was used by one that's gone since)
    if ((n = up_put(E[k].path, f.id, f.size, mtime)) < 0 || ups_write(NULL) != 0) { *why = "The memory card can't be written to"; return -1; }
    f.session[0] = 0; f.there = 0;
    r = drv_up(&f, why);
  }
  if (r != 0) return -1;
  sent(k, f.id, dir, f.md5, f.size, mtime);
  return 0;
}
static int away_there(int k, const char **why) { // (to Drive's trash)
  if (E[k].there && drv_trash(E[k].id, why) != 0) return -1;
  if (E[k].there) it_went(E[k].id);
  drive.there += E[k].there;
  there_not(k); both_not(k);
  return 0;
}

// ---------- what's to be done, several at once ----------
// A small file's time goes into asking for it, not into its bytes: up to four are on their way together (they come to six
// megabytes at most). The big ones go one by one, after them. One that Drive turns down, or that breaks off, is done by
// itself once the others are through, with all the patience there is (drv_wait); so whatever's wrong is waited out before
// more is asked for.
typedef struct { int e, act, again; int64_t size; } Step;
static Step *S;
static int nS, capS;
static int step_add(int e, int act) {
  if (nS == capS) { const int c = capS ? capS * 2 : 256; Step *s = realloc(S, (size_t)c * sizeof *s); if (!s) return no_mem(); S = s; capS = c; }
  S[nS++] = (Step){e, act, 0, act == FILE_UP ? E[e].size : act == FILE_DOWN ? E[e].tsize : 0};
  return 0;
}
static int cmp_steps(const void *a, const void *b) { // (small before big, thumbnails first of all)
  const Step *x = a, *y = b;
  const int p = x->size > SMALL ? 2 : strncmp(E[x->e].path, "_app/thumbs/", 12) != 0, q = y->size > SMALL ? 2 : strncmp(E[y->e].path, "_app/thumbs/", 12) != 0;
  return p != q ? p - q : x->size != y->size ? (x->size < y->size ? -1 : 1) : strcmp(E[x->e].path, E[y->e].path);
}
#define FLY 4
typedef struct {
  Step *s; // (NULL: free)
  int64_t size, mtime;
  const char *dir;
  DrvPut put;
  DrvTap tap;
  LvReq want, rq;
  const char *hs[8];
  char auth[AUTH], url[400], full[1500], to[800];
} Fly;
static struct { LvMany *m; Fly *f; uint64_t slow; } A; // (slow: one at a time until then)
static Fly *fly_free(const Step *s) {
  int on = 0;
  int64_t all = s->size;
  Fly *f = NULL;
  for (int k = 0; A.m && A.f && k < FLY; k++) if (A.f[k].s) { on++; all += A.f[k].s->size; } else if (!f) f = &A.f[k];
  return f && (!on || (on < (A.slow > drv_now() ? 1 : FLY) && all <= SMALL * 3 / 2 && lv_many_room(A.m) > 0)) ? f : NULL;
}
static int fly(Fly *f, Step *s) { // (1: it's on its way; 0: there's nothing to do any more; -1: it's to be done by itself)
  static const char *const hj[] = {"Content-Type: application/json; charset=UTF-8", NULL};
  const char *why = NULL;
  const int k = s->e;
  f->to[0] = 0;
  if (s->act == FILE_UP) {
    const int is = look(k), n = E[k].there ? 0 : smap_get(&ups, E[k].path);
    if (is <= 0) return is;
    if (E[k].there || E[k].size <= 0 || E[k].size > SMALL || n < 0 || U[n].size != E[k].size || U[n].mtime != E[k].mtime || !(f->dir = dir_for(E[k].path, &why))) return -1;
    full_path(k, f->full, sizeof f->full);
    f->size = E[k].size; f->mtime = E[k].mtime;
    drv_put_make(&f->put, f->full, (uint64_t)f->size, name_of(E[k].path), f->dir, U[n].id, 0);
    f->want = f->put.rq;
    snprintf(f->url, sizeof f->url, "%s", f->put.url);
  } else if (!E[k].there) return 0;
  else if (s->act == FILE_DOWN) {
    char p[8];
    snprintf(p, sizeof p, "p%d", (int)(f - A.f));
    state_path(p, f->to, sizeof f->to);
    lv_md5_init(&f->tap.m);
    f->tap.bad = 0;
    f->want = (LvReq){.tap = drv_tap, .tap_u = &f->tap};
    snprintf(f->url, sizeof f->url, "%s/%s?alt=media", drv_files, E[k].id);
  } else {
    f->want = (LvReq){.method = "PATCH", .headers = hj, .body = "{\"trashed\":true}", .body_len = 16};
    snprintf(f->url, sizeof f->url, "%s/%s", drv_files, E[k].id);
  }
  if (drv_refresh(&why) != 0) return -1;
  f->rq = drv_signed(&f->want, f->hs, f->auth);
  f->s = lv_many_req(A.m, f->url, NULL, &f->rq, f->to[0] ? f->to : NULL, f->to[0] ? (size_t)-1 : 1u << 20, &drv_cancel, f) ? s : NULL;
  return f->s ? 1 : -1;
}
static int landed(Fly *f, const LvGot *g) { // (1: it's done; 0: it's to be done by itself)
  const char *why = NULL;
  char own5[33];
  const int k = f->s->e, act = f->s->act;
  if (g->st == 401) drv_token_over();
  if (drv_too_fast(g->st, g->b)) A.slow = drv_now() + 20000000;
  if (act == FILE_UP) {
    char id[80], md5[33];
    if ((g->st != 200 && g->st != 201 && g->st != 409) || drv_put_took(&f->put, g->st, g->b, g->n, id, md5, &why) != 0) return 0;
    if (drv_tap_says(&f->put.tap, (uint64_t)f->size, f->full, own5) != 0) return 0;
    if (strcmp(own5, md5)) { there_is(k, id, f->dir, md5, -1); return 0; } // (an older one that got there after all: over that)
    sent(k, id, f->dir, md5, f->size, f->mtime);
    return 1;
  }
  if (g->st == 404) { if (act == FILE_DOWN) there_not(k); else away_there(k, &why); return 1; }
  if (g->st != 200) return 0;
  if (act == FILE_DOWN) {
    if (drv_tap_says(&f->tap, g->n, f->to, own5) != 0 || strcmp(own5, E[k].md5)) { remove(f->to); return 0; }
    if (in_place(k, f->to, own5, &why) != 0) { remove(f->to); return 0; }
    return 1;
  }
  drive.there++;
  it_went(E[k].id);
  there_not(k); both_not(k);
  return 1;
}
static void step_over(const Step *s) { drive.done++; drive.bytes_left -= s->size; }
static void failed(int k, const char *why) {
  drv_failed(E[k].path, why && *why ? why : "It didn't go through");
  E[k].failed = 1;
  LOG("drive: %s: %s\n", E[k].path, why && *why ? why : "failed");
}
static void alone(Step *s) {
  const char *why = NULL;
  const int k = s->e;
  drv_file_is(E[k].path);
  if (s->act == FILE_UP && R.full) { E[k].failed = 1; step_over(s); return; }
  if (s->act == FILE_DOWN && R.room >= 0 && E[k].tsize > R.room - SPARE) { R.no_room++; R.no_room_n += E[k].tsize; step_over(s); return; }
  const int r = s->act == FILE_UP ? up(k, &why) : s->act == FILE_DOWN ? down(k, &why) : away_there(k, &why);
  if (r == 0) { step_over(s); return; }
  if (R.oom || trouble(why)) return;
  if (R.full && s->act == FILE_UP) { alone(s); return; }
  if (!s->again++) return; // (once more, after all the others)
  failed(k, why);
  step_over(s);
}
static void now_and_then(void) { if (R.dirty && drv_now() - R.saved > 30000000) synced_save(0); }
static void run(void) { // (all the steps there are)
  Step *wait[FLY];
  int nw = 0, on = 0, at = 0;
  if (nS) qsort(S, (size_t)nS, sizeof *S, cmp_steps);
  drive.total += nS;
  for (int k = 0; k < nS; k++) drive.bytes_left += S[k].size;
  while (!ended()) {
    Fly *f = nw || at == nS || S[at].size > SMALL || (S[at].act == FILE_UP && (!S[at].size || R.full)) ? NULL : fly_free(&S[at]);
    LvGot g;
    if (f) {
      Step *s = &S[at++];
      drv_file_is(E[s->e].path);
      const int r = s->act == FILE_DOWN && R.room >= 0 && s->size > R.room - SPARE ? -1 : fly(f, s);
      if (r > 0) on++; else if (r == 0) step_over(s); else wait[nw++] = s;
    } else if (on) {
      if (!lv_many_next(A.m, 200, &g)) continue;
      f = g.tag;
      on--;
      if (landed(f, &g)) step_over(f->s); else if (!ended()) wait[nw++] = f->s;
      free(g.b);
      f->s = NULL;
    } else if (nw) alone(wait[--nw]);
    else if (at < nS) alone(&S[at++]);
    else break;
    now_and_then();
  }
  for (int k = 0; A.f && k < FLY; k++) if (A.f[k].s) { lv_many_stop(A.m, &A.f[k]); if (A.f[k].to[0]) remove(A.f[k].to); A.f[k].s = NULL; }
  for (int k = 0; k < nS && !ended(); k++) if (S[k].again == 1) alone(&S[k]);
  came_now();
  nS = 0;
}
static int ids_for_all(void) { // (each new one's id, noted before anything goes)
  int want = 0, some = 0;
  for (int k = 0; k < nS; k++) want += S[k].act == FILE_UP && !E[S[k].e].there;
  if (!want) return 0;
  drv_ids_want(want + 10); // (their folders)
  for (int k = 0; k < nS; k++) {
    const Ent *e = &E[S[k].e];
    if (S[k].act != FILE_UP || e->there) continue;
    const int n = smap_get(&ups, e->path);
    char id[80];
    if (n >= 0 && U[n].size == e->size && U[n].mtime == e->mtime) continue; // (it broke off last time: it goes on)
    if (n >= 0) snprintf(id, sizeof id, "%s", U[n].id); else if (drv_new_id(id, sizeof id) != 0) break;
    if (up_put(e->path, id, e->size, e->mtime) < 0) return -1;
    some = 1;
  }
  return some ? ups_write(NULL) : 0;
}

// ---------- the lists (LvListsDo) ----------
static struct { int from, to; } *V; // (files that got new names here)
static int nV, capV;
static void moved(void *u, const char *from, const char *to) {
  (void)u;
  const int a = ent(from), b = a < 0 ? -1 : ent(to);
  if (b < 0) return;
  const Ent was = E[a];
  here_is(b, was.size, was.mtime);
  memcpy(E[b].own5, was.own5, sizeof was.own5);
  here_not(a);
  if (nV == capV) { const int c = capV ? capV * 2 : 32; void *v = realloc(V, (size_t)c * sizeof *V); if (!v) { no_mem(); return; } V = v; capV = c; }
  V[nV].from = a; V[nV++].to = b;
}
// (the same file in Drive gets that name too: nothing goes up again for it)
static int moved_there(int a, int b, const char **why) {
  const char *dir = dir_for(E[b].path, why);
  if (!dir || drv_move(E[a].bid, name_of(E[b].path), E[a].dir, dir, why) != 0) return -1;
  const int noted = E[a].noted;
  there_is(b, E[a].bid, dir, E[a].bmd5, E[a].bsize);
  both_is(b, E[a].bid, E[a].bmd5, E[b].size, E[b].mtime);
  E[b].noted = (uint8_t)noted;
  E[b].sent = 1;
  there_not(a); both_not(a);
  return 0;
}
static int is_ours_there(int k) { return E[k].both && E[k].there && !strcmp(E[k].id, E[k].bid) && !strcmp(E[k].md5, E[k].bmd5); }
// (where each video was left goes with its number. An open vault's is the app's)
static void places_renumbered(const LvRenum *r, int n) {
  char p[800];
  size_t z;
  snprintf(p, sizeof p, "%s/" LV_RESUME, R.card.root);
  char *t = (char *)lv_read_all(p, key_of(), &z);
  Text o = {0};
  int some = 0;
  for (const char *c = t; c && *c;) { // ("item-000123" becomes "item-000200": all in one go, as one's new number may be another's old one)
    const char *q = *c == '"' ? strchr(c + 1, '"') : NULL;
    int k = 0;
    while (q && k < n && (strlen(r[k].id) != (size_t)(q - c - 1) || strncmp(r[k].id, c + 1, strlen(r[k].id)))) k++;
    if (q && k < n) { add(&o, "\"%s\"", r[k].nid); some = 1; }
    else add(&o, "%.*s", q ? (int)(q + 1 - c) : (int)strcspn(c + 1, "\"") + 1, c);
    c = q ? q + 1 : c + strcspn(c + 1, "\"") + 1;
  }
  if (some && !o.bad) lv_write_all(p, key_of(), o.s, o.n);
  free(t); free(o.s);
}
static int l_renumber(void *u, const LvRenum *r, int n) {
  (void)u;
  if (ended()) return -1;
  nV = 0;
  const int open = open_now();
  if (lv_card_renumber(&R.card, r, n, where, moved, NULL) != 0) { because("An item's new number couldn't be written to the card"); return -1; }
  if (!open) places_renumbered(r, n);
  int some = 0;
  for (int k = 0; k < nV && !ended(); k++) {
    const int a = V[k].from, b = V[k].to;
    const char *why = NULL;
    if (E[a].here || !E[b].here || E[b].there || !is_ours_there(a) || E[b].size != E[a].bsize || E[b].mtime != E[a].bmtime) continue;
    if (moved_there(a, b, &why) != 0) { if (trouble(why)) return -1; continue; } // (else it goes up under its new name, and the old one goes)
    some = 1;
  }
  return some && !ended() ? there_anew() : ended() ? -1 : 0; // (one that had the same name was hidden behind ours)
}
static int l_raise(void *u, long next) {
  (void)u;
  if (ended()) return -1;
  if (lv_card_raise(&R.card, next) == 0) return 0;
  because("The memory card can't be written to");
  return -1;
}
static int l_ours(void *u, char *text[LV_LISTS]) {
  (void)u;
  memset(text, 0, LV_LISTS * sizeof *text);
  if (ended()) return -1;
  if (lv_card_ours(&R.card, text) == 0) return 0;
  because("The vault's lists couldn't be read from the memory card, or written to it");
  return -1;
}
static int l_take(void *u, char *const ours[LV_LISTS], const LvFolded *to) {
  (void)u;
  if (ended()) return -1;
  R.taking = 1;
  const int r = lv_card_take(&R.card, ours, to, where, NULL);
  R.taking = 0;
  if (r != 0) because("What's new in Drive couldn't be put into the vault. The next sync goes on from here");
  return r;
}
static int l_theirs(void *u, char md5[LV_LISTS][33]) {
  (void)u;
  if (ended() || lists_now() != 0 || ended()) return -1;
  for (int k = 0; k < LV_LISTS; k++) strcpy(md5[k], L[k].md5);
  return 0;
}
// (a small file of Drive's: its bytes, as they came. 0; 1: it's another by now, or gone; -1)
static int bytes_of(const char *id, const char *md5, uint8_t **b, size_t *n, const char **why) {
  char url[360], is[33];
  snprintf(url, sizeof url, "%s/%s?alt=media", drv_files, id);
  for (int go = 0; go < 3; go++) {
    const int st = drv_call(url, NULL, b, n, why);
    if (st == 200) {
      LvMd5 m;
      lv_md5_init(&m);
      lv_md5_add(&m, *b, *n);
      lv_md5_end(&m, is);
      if (!strcmp(is, md5)) return 0;
    }
    free(*b);
    *b = NULL;
    if (st == 404) return 1;
    if (st != 200) return -1;
    DrvFile *f = malloc(sizeof *f);
    if (!f) return no_mem();
    const int gone = drv_about(id, f, why), other = !gone && strcmp(f->md5, md5) != 0;
    free(f);
    if (gone < 0) return -1;
    if (gone || other) return 1;
  }
  *why = "It keeps arriving broken";
  return -1;
}
static char *words_of(uint8_t *b, size_t n) { // (as text: decrypted, if it is. b is this one's to free)
  if (!b) return strdup("");
  if (n < 16 || memcmp(b, "LVX1", 4)) return (char *)b;
  if (!R.card.has_key) { free(b); return NULL; }
  lv_chacha20_xor(R.card.key, b + 4, 0, b + 16, n - 16);
  memmove(b, b + 16, n - 16);
  b[n - 16] = 0;
  return (char *)b;
}
static void l_whose(void *u, char id[LV_LISTS][80]) { (void)u; for (int k = 0; k < LV_LISTS; k++) strcpy(id[k], L[k].id); }
static int l_fetch(void *u, int k, const char *md5, char **text) {
  (void)u;
  uint8_t *b = NULL;
  size_t n = 0;
  const char *why = NULL;
  if (ended()) return -1;
  if (strcmp(L[k].md5, md5)) return 1;
  drv_file_is(LV_LIST[k]);
  const int r = bytes_of(L[k].id, md5, &b, &n, &why);
  if (r < 0) { trouble(why); because(why); }
  if (r == 1) R.sending = 1; // (so each is asked about by itself now)
  if (r != 0) return r;
  if (k == LV_INDEX && R.card.has_key && n && (n < 16 || memcmp(b, "LVX1", 4))) { free(b); because("The vault in that folder of your Google Drive isn't Untraceable, this one is"); return -1; }
  if ((*text = words_of(b, n))) return 0;
  because(R.card.has_key ? NO_MEM : "Drive's lists are encrypted: open the vault first, then sync");
  return -1;
}
static int l_pack(void *u, int k, const char *text, char md5[33]) {
  (void)u;
  char name[8], p[800];
  if (ended()) return -1;
  snprintf(name, sizeof name, "up%d", k);
  state_path(name, p, sizeof p);
  if (state_write(name, text, strlen(text)) != 0) return -1;
  R.sending = 1;
  if (lv_md5_file(p, md5, &drv_cancel) == 0) return 0;
  because("The memory card can't be read");
  return -1;
}
static int l_send(void *u, int k, const char *md5) {
  (void)u;
  char name[8], p[800];
  const char *why = NULL;
  struct stat st;
  if (ended()) return -1;
  drv_file_is(LV_LIST[k]);
  snprintf(name, sizeof name, "up%d", k);
  state_path(name, p, sizeof p);
  DrvUp f = {.path = p, .name = name_of(LV_LIST[k]), .parent = dir_for(LV_LIST[k], &why), .there = L[k].id[0] != 0};
  if (f.there) snprintf(f.id, sizeof f.id, "%s", L[k].id);
  else if (f.parent && drv_new_id(f.id, sizeof f.id) == 0 && (up_put(LV_LIST[k], f.id, 0, 0) < 0 || ups_write(NULL) != 0)) return -1; // (noted as any other file's is)
  if (f.parent && stat(p, &st) != 0) { because("The memory card can't be read"); return -1; }
  f.size = f.parent ? st.st_size : 0;
  if (!f.parent || drv_up(&f, &why) != 0) { trouble(why); because(why); return -1; }
  snprintf(L[k].id, sizeof L[k].id, "%s", f.id);
  strcpy(list_id[k], L[k].id);
  strcpy(L[k].md5, md5);
  strcpy(at5[k], md5);
  remove(p);
  return 0;
}
static char *l_note(void *u) { (void)u; return state_read("note"); }
static int l_note_is(void *u, const char *text) { (void)u; return ended() ? -1 : state_write("note", text, strlen(text)); }
static void kept_name(int k, const char *md5, char o[48]) { snprintf(o, 48, "l%d-%.32s", k, md5); }
static char *l_kept(void *u, int k, const char *md5) { (void)u; char n[48]; kept_name(k, md5, n); return state_read(n); }
static int l_keep(void *u, int k, const char *md5, const char *text) { (void)u; char n[48]; kept_name(k, md5, n); return ended() ? -1 : state_write(n, text, strlen(text)); }
static int other_one(const char *name, const char *is) { return !strncmp(name, is, 3) && strcmp(name, is); }
static void l_sweep(void *u, int k, const char *md5) { (void)u; char n[48]; kept_name(k, md5, n); state_sweep(other_one, n); }
static int there(const char *path) { const int k = smap_get(&by_path, path); return k >= 0 && E[k].there ? k : -1; }
static int here(const char *path) { const int k = smap_get(&by_path, path); return k >= 0 && E[k].here ? k : -1; }
static void late(void *u, const char *rel, const char *uid) { // (what our list names, and isn't there yet: saved while the sync was at it)
  (void)u;
  const int k = found(rel, uid);
  if (k >= 0 && !E[k].there && !E[k].failed) step_add(k, FILE_UP);
}
static int l_ready(void *u, const char *index) {
  (void)u;
  if (ended()) return -1;
  nS = 0;
  if (lv_fold_files(index, R.card.discreet, late, NULL) != 0) return no_mem();
  const int key = here("_app/key.check");
  if (key >= 0 && !E[key].there) step_add(key, FILE_UP);
  if (nS) { if (ids_for_all() != 0) return -1; run(); }
  if (R.full) because(FULL); // (no list may name what isn't there)
  if (key >= 0 && !E[key].there && !ended()) { because("The vault's key check didn't get to your Google Drive: without it no other device could open it"); return -1; }
  return ended() || R.full ? -1 : 0;
}
static int ask(int there, int gone, int of) { // (more than half of it is to go: that's for the user to say)
  if (gone <= 20 || gone * 2 <= of || drv_sync_flags & DRIVE_SURE) return 0;
  char t[200];
  snprintf(t, sizeof t, there ? "%d of the %d items in your Google Drive would be deleted there, as they were deleted on this Vita" : "%d of this vault's %d items would be deleted here, as they were deleted in Google Drive or on the PC", gone, of);
  because(t);
  drive.ask = there ? 2 : 1;
  return -1;
}
static int l_may(void *u, int gone, int of, int t_gone, int t_of) { (void)u; return ask(0, gone, of) || ask(1, t_gone, t_of) ? -1 : 0; }
static int lists(int send, LvListsDid *did) {
  LvListsDo d = {.file = known, .synced = !R.first, .discreet = R.card.discreet, .raise = l_raise, .ours = l_ours, .renumber = l_renumber, .take = l_take, .ready = l_ready, .theirs = l_theirs, .whose = l_whose,
                 .fetch = l_fetch, .pack = l_pack, .send = l_send, .note = l_note, .note_is = l_note_is, .kept = l_kept, .keep = l_keep, .sweep = l_sweep, .may = l_may};
  int helper;
  for (int k = 0; k < nE; k++) if (E[k].here || E[k].there) { const long n = lv_file_number(E[k].path, &helper); if (n > d.top) d.top = n; }
  const int r = lv_lists_sync(&d, send, did);
  if (r == LISTS_ODD_THERE) because("One of the vault's lists in your Google Drive can't be read. Nothing was changed there");
  if (r == LISTS_ODD_HERE) because("One of this vault's lists can't be read. Nothing was changed");
  if (r == LISTS_BUSY) because("Another device is syncing right now. Try again in a minute");
  return r || ended() ? -1 : 0;
}

// ---------- where videos were left ----------
// (resume.json, each video by itself: {"item-000123":{"t":61,"at":1766600000000}}. The later one of the two counts; and one that
//  only one side has now was let go of on the other, watched to its end, if both had it after the last sync and it's no later than that)
typedef struct { char id[100]; double t[3], at[3]; int in; } Place; // (ours, theirs, what both had; in: a bit for each that has it)
static int places_in(const char *text, int of, Place **p, int n) { // (put to those there are; how many now. -1: that's none of these, -2: no memory)
  Json j;
  if (!text || json_parse(&j, text, strlen(text)) != 0) return -1;
  if (!j.n || j.t[0].type != J_OBJ) { json_free(&j); return -1; }
  const int more = j.t[0].size;
  Place *q = realloc(*p, (size_t)(n + more + 1) * sizeof *q);
  if (!q) { json_free(&j); return -2; }
  *p = q;
  SMap m = SMAP_OF(0);
  int bad = smap_init(&m, n + more, 0) != 0;
  for (int k = 0; !bad && k < n; k++) bad |= smap_put(&m, q[k].id, k) != 0;
  for (int v = more ? json_at(&j, 0, 0) : -1; v > 0 && !bad; v = json_next(&j, 0, v)) {
    if (j.t[v].type != J_OBJ) continue;
    char id[100];
    json_str(&j, v - 1, id, sizeof id);
    if (!id[0]) continue;
    int k = smap_get(&m, id);
    if (k < 0) { memset(&q[k = n], 0, sizeof *q); strcpy(q[k].id, id); bad |= smap_put(&m, q[k].id, k) != 0; n++; }
    q[k].in |= 1 << of; q[k].t[of] = json_gn(&j, v, "t"); q[k].at[of] = json_gn(&j, v, "at");
  }
  smap_free(&m);
  json_free(&j);
  return bad ? -2 : n;
}
static int place_now(const Place *x) { // (whose it is: 0 ours, 1 theirs. -1: it's been let go of)
  const int o = x->in & 1, t = x->in & 2;
  if (o && t) return x->at[1] > x->at[0] || (x->at[1] == x->at[0] && x->t[1] > x->t[0]);
  if (!o && !t) return -1;
  const int w = !o;
  return x->in & 4 && x->at[w] <= x->at[2] ? -1 : w;
}
static void places_text(Text *o, const Place *p, int n, int told) { // (told: for the app, which has them in hand. t 0: that one went, unless its own is a later one)
  int some = 0;
  add(o, "{");
  for (int k = 0; k < n; k++) {
    int w = place_now(&p[k]);
    const int went = w < 0;
    if (went && (!told || !(p[k].in & 1))) continue;
    if (went) w = 0;
    add(o, "%s\"", some++ ? "," : "");
    for (const char *c = p[k].id; *c; c++) if ((unsigned char)*c >= 32) add(o, *c == '"' || *c == '\\' ? "\\%c" : "%c", *c);
    add(o, "\":{\"t\":%.10g,\"at\":%.0f}", went ? 0 : p[k].t[w], p[k].at[w]);
  }
  add(o, "}");
}
static void had_name(const char *md5, char o[48]) { snprintf(o, 48, "r0-%.32s", md5); }
static void places_had(const char *md5, const char *text) { // (that's what both have now. Not kept: the next time the later one of the two counts, and none is let go of)
  char n[48];
  had_name(md5, n);
  if (state_write(n, text, strlen(text)) == 0) state_sweep(other_one, n);
}
static void places_noted(void) { // (after ours went up as it was)
  const int k = here(LV_RESUME);
  char n[48], p[1500], md5[33];
  struct stat st;
  if (k < 0 || !E[k].there || !E[k].both || strcmp(E[k].md5, E[k].bmd5)) return;
  had_name(E[k].bmd5, n);
  state_path(n, p, sizeof p);
  if (stat(p, &st) == 0) return;
  full_path(k, p, sizeof p);
  size_t z = 0;
  uint8_t *b = lv_read_all(p, NULL, &z);
  if (!b) return;
  LvMd5 m;
  lv_md5_init(&m);
  lv_md5_add(&m, b, z);
  lv_md5_end(&m, md5);
  if (strcmp(md5, E[k].bmd5)) { free(b); return; } // (the app has written it since)
  char *t = words_of(b, z);
  if (t) places_had(md5, t);
  free(t);
}
static int places(int k, const char **why) { // (0, or -1)
  char full[1500], had[48], *theirs, *ours, *both = NULL;
  uint8_t *b = NULL;
  size_t n = 0;
  full_path(k, full, sizeof full);
  int r = bytes_of(E[k].id, E[k].md5, &b, &n, why);
  if (r != 0) return r < 0 ? -1 : 0;
  if (!(theirs = words_of(b, n))) return no_mem();
  ours = (char *)lv_read_all(full, key_of(), &n);
  if (E[k].both) { had_name(E[k].bmd5, had); both = state_read(had); }
  Place *p = NULL;
  Text t = {0}, told = {0};
  int all = places_in(ours, 0, &p, 0), his = 1, mine = all >= 0;
  if (all != -2 && (r = places_in(theirs, 1, &p, all < 0 ? 0 : all)) >= 0) {
    if (all >= 0 && both) { const int m = places_in(both, 2, &p, r); if (m == -2) r = -2; else if (m >= 0) r = m; }
    all = r;
  } else his = 0; // (one that can't be read: the other, then)
  if (all < 0 || r == -2) { r = all == -2 || r == -2 ? no_mem() : 0; goto out; }
  for (int j = 0; j < all; j++) {
    const Place *x = &p[j];
    const int w = place_now(x);
#define SAYS(of) (w < 0 ? !(x->in & (1 << (of))) : (x->in & (1 << (of))) && x->t[of] == x->t[w] && x->at[of] == x->at[w])
    mine &= SAYS(0); his &= SAYS(1);
#undef SAYS
  }
  places_text(&t, p, all, 0); places_text(&told, p, all, 1);
  if (t.bad || told.bad) { r = no_mem(); goto out; }
  r = 0;
  if (!mine) { // (an open vault's are the app's: it takes them in, and writes them)
    if (open_now()) r = brought(LV_RESUME, told.s) && drive_host->flush(drive_host->u) == 0 ? 0 : -1;
    else { folders_for(full); r = lv_write_all(full, key_of(), t.s, t.n); }
    if (r != 0) { *why = "The memory card can't be written to"; goto out; }
  }
  look(k);
  if (his) { both_is(k, E[k].id, E[k].md5, E[k].size, E[k].mtime); places_had(E[k].md5, theirs); } // (if maybe written otherwise)
  else r = step_add(k, FILE_UP);
out:
  free(t.s); free(told.s); free(p); free(ours); free(theirs); free(both);
  return r;
}

// ---------- the files, both ways ----------
static const LvSaid *said_now;
static int precious(const char *p) { return !strcmp(p, "_app/key.check") || !strcmp(p, "_app/settings.json") || !strncmp(p, "_app/kv/", 8); } // (never deleted by a sync: only put back)
static int act_of(int k) {
  const Ent *e = &E[k];
  if (!e->here && !e->there) return FILE_FINE;
  const int new_there = e->there && e->both && strcmp(e->md5, e->bmd5) != 0, newer = e->here && e->both && new_here(k), said = lv_said_of(said_now, e->path);
  const int act = lv_file_act(e->here, e->there, e->both, newer, new_there, said);
  if (act == FILE_DOWN && e->twin && e->here) return FILE_TWO; // (both were sent at the same moment: neither knew of the other)
  if (!strcmp(e->path, LV_RESUME)) return !e->there ? FILE_UP : !e->here || !e->both || newer || new_there ? FILE_TWO : FILE_FINE; // (each device writes it in its own way: only what it says counts)
  return !precious(e->path) ? act : act == FILE_GONE_THERE ? FILE_UP : act == FILE_GONE_HERE ? FILE_DOWN : act;
}
// (The Vita's clock went over to summer time, or its time zone was changed: every file's time is another by the same hours. Were
//  they looked through each, it would take as long as sending them all)
static void clock_moved(void) {
  int64_t by = 0;
  int n = 0, of = 0, seen = 0;
  for (int pass = 0; pass < 2; pass++) {
    for (int k = 0; k < nE; k++) {
      if (!E[k].here || !E[k].both || E[k].size != E[k].bsize || E[k].mtime == E[k].bmtime) continue;
      const int64_t d = E[k].mtime - E[k].bmtime;
      if (!pass) { of++; if (!n) by = d; n += d == by ? 1 : -1; } // (which one most of them have, if one does)
      else if (d == by) n++;
    }
    if (!pass) n = 0;
  }
  if (n < 8 || n * 10 < of * 9 || by % 900000 || by > 26ll * 3600000 || by < -26ll * 3600000) return;
  for (int k = 0; k < nE && seen < 4; k++) { // (a few of them say whether that's so)
    if (!E[k].here || !E[k].both || E[k].size != E[k].bsize || E[k].mtime - E[k].bmtime != by || E[k].size > SMALL) continue;
    seen++;
    if (strcmp(ours5(k), E[k].bmd5)) return;
  }
  LOG("drive: the clock has moved by %d minutes\n", (int)(by / 60000));
  for (int k = 0; seen && k < nE; k++) if (E[k].here && E[k].both && E[k].size == E[k].bsize && E[k].mtime - E[k].bmtime == by) E[k].bmtime = E[k].mtime;
  R.dirty++;
}
// (one that has another name in Drive now is given that here: nothing comes again for it)
static void renamed_here(int a, int k) {
  char from[1500], to[1500];
  if (look(a) <= 0 || look(k) != 0) return;
  full_path(a, from, sizeof from);
  full_path(k, to, sizeof to);
  if (in_use(from)) return;
  folders_for(to);
  if (rename(from, to) != 0) return;
  char md5[33];
  strcpy(md5, E[a].bmd5);
  const int64_t size = E[a].size, mtime = E[a].mtime;
  here_not(a); both_not(a);
  here_is(k, size, mtime);
  strcpy(E[k].own5, md5);
  both_is(k, E[k].id, E[k].md5, size, mtime);
  came(k);
}
typedef struct { int64_t size; int e; } Sized;
static int cmp_sized(const void *a, const void *b) { const Sized *x = a, *y = b; return x->size != y->size ? (x->size < y->size ? -1 : 1) : x->e - y->e; }
// (ours at this path that another one hides: it's still there under this name. 1; 0: it isn't; -1)
static int behind(int k, char dir[80], const char **why) {
  DrvFile *f = malloc(sizeof *f);
  if (!f) return no_mem();
  int r = drv_about(E[k].bid, f, why);
  r = r < 0 ? -1 : r == 0 && !strcmp(f->name, name_of(E[k].path)) && !strcmp(f->md5, E[k].bmd5);
  snprintf(dir, 80, "%s", f->parent);
  free(f);
  return r;
}
static int new_names(uint8_t *act, const int all) { // (files that only have another name, on either side. 0, or -1)
  // renamed there
  SMap ids = SMAP_OF(0), md5s = SMAP_OF(0);
  int bad = 0;
  for (int k = 0; k < all && !bad; k++) if (act[k] == FILE_GONE_THERE && E[k].both) bad = smap_put(&ids, E[k].bid, k) != 0 || smap_put(&md5s, E[k].bmd5, k) != 0;
  for (int k = 0; k < all && !bad && !ended(); k++) {
    if (act[k] != FILE_DOWN || E[k].here) continue;
    int a = smap_get(&ids, E[k].id);
    if (a < 0 || strcmp(E[a].bmd5, E[k].md5)) a = smap_get(&md5s, E[k].md5);
    if (a < 0 || !E[a].here || E[a].size != E[k].tsize || is_app(E[a].path) != is_app(E[k].path)) continue;
    renamed_here(a, k);
    if (E[k].here) act[a] = act[k] = FILE_FINE;
  }
  smap_free(&ids); smap_free(&md5s);
  came_now();
  if (bad) return no_mem();
  // renamed here
  Sized *z = NULL;
  int n = 0;
  for (int k = 0; k < all; k++) if (E[k].both && !E[k].here && E[k].there && ((act[k] == FILE_GONE_HERE && is_ours_there(k)) || (act[k] == FILE_DOWN && strcmp(E[k].id, E[k].bid)))) n++;
  if (!n) return 0;
  if (!(z = malloc((size_t)n * sizeof *z))) return no_mem();
  n = 0;
  for (int k = 0; k < all; k++) if (E[k].both && !E[k].here && E[k].there && ((act[k] == FILE_GONE_HERE && is_ours_there(k)) || (act[k] == FILE_DOWN && strcmp(E[k].id, E[k].bid)))) z[n++] = (Sized){E[k].bsize, k};
  qsort(z, (size_t)n, sizeof *z, cmp_sized);
  for (int k = 0; k < all && !ended(); k++) {
    if (act[k] != FILE_UP || E[k].there || !E[k].here) continue;
    int a = 0, b = n;
    while (a < b) { const int m = (a + b) / 2; if (z[m].size < E[k].size) a = m + 1; else b = m; }
    for (; a < n && z[a].size == E[k].size; a++) {
      const int o = z[a].e, hides = o >= 0 && act[o] == FILE_DOWN;
      const char *why = NULL, *dir;
      char from[80];
      if (o < 0 || is_app(E[o].path) != is_app(E[k].path) || strcmp(ours5(k), E[o].bmd5)) continue;
      const int is = hides ? behind(o, from, &why) : 1;
      if (is < 0) { if (trouble(why)) break; continue; }
      if (!is) { z[a].e = -1; continue; }
      if (!hides) { if (moved_there(o, k, &why) == 0) act[o] = act[k] = FILE_FINE; }
      else if ((dir = dir_for(E[k].path, &why)) && drv_move(E[o].bid, name_of(E[k].path), from, dir, &why) == 0) {
        const int noted = E[o].noted;
        there_is(k, E[o].bid, dir, E[o].bmd5, E[o].bsize);
        both_is(k, E[o].bid, E[o].bmd5, E[k].size, E[k].mtime);
        E[k].noted = (uint8_t)noted;
        E[k].sent = 1;
        both_not(o);
        act[k] = FILE_FINE;
      }
      if (act[k] != FILE_FINE) { trouble(why); break; }
      z[a].e = -1;
      break;
    }
  }
  free(z);
  return ended() ? -1 : 0;
}
static void gone_there(int k) { // (deleted in Drive, or on the PC: here too, to the trash)
  char p[1500];
  const int64_t size = E[k].size, mtime = E[k].mtime;
  const int is = look(k);
  full_path(k, p, sizeof p);
  if (is < 0) { failed(k, "The card couldn't be read"); return; }
  if (is && (E[k].size != size || E[k].mtime != mtime)) return; // (another one by now)
  if (is && in_use(p)) return;                                  // (the next time)
  if (is && lv_trash(R.card.root, p, lv_delete_for_good) != 0) { failed(k, "It couldn't be deleted from the card"); return; }
  drive.here += is;
  if (R.room >= 0 && lv_delete_for_good) R.room += size;
  here_not(k); both_not(k);
}
static int beside(int k, const char **why) { return kept_beside(k, why) < 0 ? -1 : step_add(k, FILE_UP); } // (changed on both sides, and no item's: ours goes over it)
static int two(int k, const char **why) { // (one on each side)
  if (!strcmp(E[k].path, LV_RESUME)) return places(k, why);
  if (same_in_both(k)) { both_is(k, E[k].id, E[k].md5, E[k].size, E[k].mtime); return 0; }
  if (ended()) return 0;
  if (is_app(E[k].path)) return step_add(k, FILE_DOWN);
  if (lv_said_of(said_now, E[k].path) & FILE_OF_ITEM) { LOG("drive: %s isn't the same on both sides\n", E[k].path); return 0; } // (each keeps its own)
  return beside(k, why);
}
// (a moment after a sync Drive's list may not tell yet of all that it sent: what would count as deleted there is asked about by
//  itself. Once twenty of them were gone indeed, the list's believed)
static void sure_gone(uint8_t *act, const int all) {
  SMap ids = SMAP_OF(0);
  int bad = 0, gone = 0;
  for (int k = 0; k < all && !bad; k++) if (E[k].there) bad = smap_put(&ids, E[k].id, k) != 0;
  for (int k = 0; k < all && !bad && !ended() && gone < 20; k++) {
    if (!E[k].both || !E[k].here || E[k].there || lv_said_of(said_now, E[k].path) & FILE_OVER || smap_get(&ids, E[k].bid) >= 0) continue; // (that one has another name there)
    DrvFile *f = malloc(sizeof *f);
    const char *why = NULL;
    if (!f) { bad = 1; break; }
    char dir[900];
    snprintf(dir, sizeof dir, "%.*s", (int)(name_of(E[k].path) - E[k].path), E[k].path);
    if (dir[0]) dir[strlen(dir) - 1] = 0;
    const int is = drv_about(E[k].bid, f, &why);
    if (is < 0) trouble(why);
    if (is == 1) gone++;
    else if (is == 0 && !strcmp(f->name, name_of(E[k].path)) && !strcmp(f->parent, dir_id(dir))) { there_is(k, E[k].bid, f->parent, f->md5, f->size); act[k] = (uint8_t)act_of(k); }
    else act[k] = FILE_FINE; // (it can't be told; or it has a name there that the list doesn't tell yet: the next time)
    free(f);
  }
  smap_free(&ids);
  if (bad) no_mem();
}
static int nowhere;
static void miss(void *u, const char *rel, const char *uid) { // (an item whose own file is on neither side)
  (void)u;
  if (!uid || nowhere) return;
  const int k = smap_get(&by_path, rel);
  if (k >= 0 && (E[k].here || E[k].there)) return;
  OWN_EACH(j, strtol(uid, NULL, 10)) if (E[own[j].e].here || E[own[j].e].there) return;
  nowhere = 1;
}
static int files(const LvListsDid *did) { // (all but what's to be deleted in Drive. 0, or -1)
  // (the list names one that Drive had only after its files were looked at: once more)
  nowhere = 0;
  if (did->added && did->index && lv_fold_files(did->index, R.card.discreet, miss, NULL) != 0) return no_mem();
  if (nowhere && there_anew() != 0) return -1;
  LvSaid *s = lv_said(did->index, did->gone, R.card.discreet, on_either, NULL);
  uint8_t *act = malloc((size_t)nE + 1);
  const int n = nE;
  int here = 0, there = 0, ih = 0, it = 0, r = -1;
  if (!s || !act) { no_mem(); goto out; }
  said_now = s;
  clock_moved();
  for (int k = 0; k < n && !ended(); k++) act[k] = (uint8_t)act_of(k);
  if (R.fresh && !ended()) sure_gone(act, n);
  if (ended() || new_names(act, n) != 0) goto out;
  for (int k = 0; k < n; k++) { here += act[k] == FILE_GONE_THERE; there += act[k] == FILE_GONE_HERE || act[k] == FILE_AWAY; ih += E[k].here; it += E[k].there; }
  if (ask(0, here, ih) != 0 || ask(1, there, it) != 0) goto out;
  drive.total += here;
  for (int k = 0; k < n && !ended(); k++) if (act[k] == FILE_GONE_THERE) { drv_file_is(E[k].path); gone_there(k); drive.done++; }
  nS = 0;
  for (int k = 0; k < n && !ended(); k++) {
    const char *why = NULL;
    if (act[k] == FILE_DOWN && E[k].both && !E[k].here && strcmp(E[k].id, E[k].bid)) { // (the one there that was ours, taken away here: it's in the way)
      char dir[80];
      const int is = behind(k, dir, &why);
      if (is < 0 || (is && drv_trash(E[k].bid, &why) != 0)) { if (trouble(why)) break; continue; }
      if (is) it_went(E[k].bid);
      both_not(k);
    }
    if (act[k] == FILE_UP || act[k] == FILE_DOWN) step_add(k, act[k]);
    if (act[k] == FILE_TWO && two(k, &why) != 0 && !trouble(why)) failed(k, why);
  }
  if (!ended() && ids_for_all() == 0) run();
  r = ended() ? -1 : 0;
out:
  said_now = NULL;
  lv_said_free(s);
  free(act);
  return r;
}
// What's done with, in Drive (and here: what came for an item that was deleted meanwhile): only once the lists there say so
static int gone_here(const LvListsDid *did) {
  int todo = 0, r = -1;
  for (int go = 0; go < 2; go++) {
    LvSaid *s = lv_said(did->index, did->gone, R.card.discreet, on_either, NULL);
    if (!s) return no_mem();
    said_now = s;
    nS = todo = 0;
    for (int k = 0; k < nE && !ended(); k++) {
      const int act = act_of(k);
      if (act != FILE_GONE_HERE && act != FILE_AWAY) continue;
      const int is = look(k);
      if (is && act == FILE_GONE_HERE) continue; // (it's here again: it stays)
      if (is) { gone_there(k); if (E[k].here) continue; }
      if (E[k].there) { step_add(k, FILE_GONE_HERE); todo++; }
    }
    said_now = NULL;
    lv_said_free(s);
    // (another device may have given one of them another name since. A few are asked about each; for more, all are looked at once more)
    if (!todo || ended() || go) break;
    int late = todo > 4; // (Drive's list may be a moment behind)
    for (int w = 0; late && w < 6 && !ended(); w++) {
      if (w) drv_rest(1000);
      if (there_anew() != 0) return -1;
      late = 0;
      for (int k = 0; k < LV_LISTS; k++) late |= strcmp(at5[k], L[k].md5) != 0;
    }
    if (todo > 4 && !late) continue;
    int w = 0;
    for (int k = 0; k < nS && !ended(); k++) {
      DrvFile *f = malloc(sizeof *f);
      const char *why = NULL;
      if (!f) return no_mem();
      const int e = S[k].e, is = drv_about(E[e].id, f, &why);
      if (is < 0) trouble(why);
      if (is == 1) { there_not(e); both_not(e); }
      if (is == 0 && !strcmp(f->name, name_of(E[e].path)) && !strcmp(f->parent, E[e].dir) && !strcmp(f->md5, E[e].md5)) S[w++] = S[k];
      free(f);
    }
    nS = w;
    break;
  }
  if (!ended()) run();
  r = ended() ? -1 : 0;
  return r;
}

// What's in Drive twice, once two devices had sent it at the same moment: the one that doesn't count goes, if it says the same as the
// one that does, or is what was deleted here, or was sent by this device (all in it is in the other one by now, or kept beside it).
// Left there, it would come up again when the other one's deleted. Another device's is that one's to take away: what's in it isn't here
static void twins_go(void) {
  int gone = 0;
  for (int j = 0; j < nT && gone < 40 && !ended(); j++) {
    const Ent *e = T[j].k >= 0 ? &E[T[j].k] : NULL;
    const int l = e ? -1 : -1 - T[j].k;
    if (!T[j].id[0] || !strcmp(T[j].id, e ? e->id : L[l].id)) continue;
    const int same = e ? e->there && !strcmp(e->md5, T[j].md5) : !strcmp(L[l].md5, T[j].md5), done = e ? (e->both && strcmp(e->bid, T[j].id)) || (!e->here && !e->there) : 1;
    if (!same && !(T[j].mine && done) && !(e && !e->here && !e->there && T[j].had)) continue;
    DrvFile *f = malloc(sizeof *f);
    const char *why = NULL;
    if (!f) return;
    const int is = drv_about(T[j].id, f, &why);
    if (is == 1 || (is == 0 && !strcmp(f->md5, T[j].md5) && !strcmp(f->name, name_of(e ? e->path : LV_LIST[l])) && drv_trash(T[j].id, &why) == 0)) { smap_set(&put_by, T[j].id, 1); it_went(T[j].id); T[j].id[0] = 0; gone++; }
    free(f);
  }
  // (one of ours that Drive's list doesn't tell of: is it gone, or only not told of yet?)
  for (int k = 0, asked = 0; k < put_by.cap && asked < 20 && !ended(); k++) {
    int told = !put_by.k[k] || put_by.v[k];
    for (int j = 0; j < nT && !told; j++) told = !strcmp(T[j].id, put_by.k[k]);
    if (told) continue;
    DrvFile *f = malloc(sizeof *f);
    const char *why = NULL;
    if (!f) return;
    asked++;
    if (drv_about(put_by.k[k], f, &why) == 1) put_by.v[k] = 1;
    free(f);
  }
  // (and what's in two folders with one path comes together in the one that counts. The other one is left there, empty)
  for (int j = 0; j < nD2 && gone < 80 && !ended(); j++) {
    char q[160];
    const char *why = NULL, *to = dir_id(D2[j].path);
    if (!strcmp(to, D2[j].id)) continue;
    snprintf(q, sizeof q, "'%s' in parents and trashed = false", D2[j].id);
    nN = 0;
    if (drv_list(q, node_in, NULL, &why) != 0) break;
    for (int k = 0; k < nN && gone < 80 && !ended(); k++) {
      char p[1800];
      snprintf(p, sizeof p, "%s/%s", D2[j].path, N[k].name);
      const int e = N[k].folder ? -1 : smap_get(&by_path, p), l = N[k].folder ? -1 : list_of(p);
      if ((e >= 0 && E[e].there && strcmp(E[e].id, N[k].id)) || (l >= 0 && L[l].id[0] && strcmp(L[l].id, N[k].id))) continue; // (that name's taken: one that says something else)
      if (drv_move(N[k].id, N[k].name, D2[j].id, to, &why) == 0) gone++;
    }
  }
}
// (two folders with the vault's name: this device has made one while Drive's list didn't tell of the older one yet. That's
//  the one now, and all is in it. Ours goes, if there's nothing in it but what was on this card)
static void root_goes(void) {
  const char *why = NULL;
  if (!root_ours[0] || !strcmp(root_ours, R.root_id)) return;
  nN = 0;
  for (int k = -1; k < nN; k++) {
    char q[160];
    if (k >= 0 && !N[k].folder) { if (smap_get(&elsewhere, N[k].id) < 0) return; continue; }
    snprintf(q, sizeof q, "'%s' in parents and trashed = false", k < 0 ? root_ours : N[k].id);
    if (nN > 20000 || ended() || drv_list(q, node_in, NULL, &why) != 0) return;
  }
  drv_trash(root_ours, &why);
}

// ---------- the whole of it ----------
static int64_t room_on(const char *root) { // (what's free on that card. -1: not known)
  char dev[16];
  const char *c = strchr(root, ':');
  SceIoDevInfo info;
  if (!c || c - root > 10) return -1;
  snprintf(dev, sizeof dev, "%.*s", (int)(c - root + 1), root);
  memset(&info, 0, sizeof info);
  return sceIoDevctl(dev, 0x3001, NULL, 0, &info, sizeof info) < 0 ? -1 : (int64_t)info.free_size;
}
// ---------- is there anything new at all? ----------
// A sync that comes by itself looks for that first: with one question to Drive, and the five lists read from the card. They say it of
// all that's done with items, on any device. What they don't tell of (a thumbnail made later, a file put into the folder by
// hand) comes with the next whole one, after six hours at the latest. When the last whole one was, and what was there then: `step`, a
// line for each of the lists and resume.json, and one for the resume.json that's here
static const char *const ASKED[] = {"index.csv", "views.csv", "deleted.csv", "edits.csv", "state.json", "resume.json", "key.check"};
#define NASKED ((int)(sizeof ASKED / sizeof *ASKED))
typedef struct { char id[80], dir[80], md5[33]; int seen; } Asked;
static void step_noted(void) {
  Text t = {0};
  add(&t, "step 1 %lld\n", (long long)time(NULL));
  const int r = here(LV_RESUME), rt = there(LV_RESUME), key = there("_app/key.check");
  for (int k = 0; k < NASKED; k++) {
    const Ent *e = k == 5 && rt >= 0 ? &E[rt] : k == 6 && key >= 0 ? &E[key] : NULL;
    if (k < LV_LISTS) add(&t, "%s\t%s\t%s\n", L[k].id[0] ? L[k].id : "-", is_app(LV_LIST[k]) ? dir_id("_app") : R.root_id, L[k].id[0] ? L[k].md5 : "-");
    else add(&t, "%s\t%s\t%s\n", e ? e->id : "-", e ? e->dir : "-", e ? e->md5 : "-");
  }
  add(&t, "%lld\t%lld\n", r >= 0 && rt >= 0 && E[r].both && !strcmp(E[r].bmd5, E[r].md5) ? (long long)E[r].bsize : -1, r >= 0 ? (long long)E[r].bmtime : 0);
  if (!t.bad) state_write("step", t.s, t.n);
  free(t.s);
}
static int asked_in(void *u, const DrvFile *f) {
  Asked *a = u;
  for (int k = 0; k < NASKED; k++) {
    if (strcasecmp(f->name, ASKED[k]) || strcmp(f->parent, a[k].dir)) continue;
    a[k].seen += !strcmp(f->id, a[k].id) && !strncmp(f->md5, a[k].md5, 32) ? 1 : strcmp(f->id, a[k].id) < 0 || !a[k].id[0] ? 100 : 0; // (another one that counts before ours)
  }
  return 0;
}
static int nothing_new(void) { // (1: there isn't; 0: there is, or it can't be told; -1: no way through, *R.why)
  char *t = state_read("step"), *p = t;
  long long when = 0, size = -1, mtime = 0;
  Asked a[NASKED];
  memset(a, 0, sizeof a);
  int ok = t && sscanf(t, "step 1 %lld", &when) == 1;
  for (int k = 0; ok && k < NASKED; k++) {
    char id[80], dir[80], md5[33];
    ok = (p = strchr(p, '\n')) && sscanf(++p, "%79[^\t]\t%79[^\t]\t%32s", id, dir, md5) == 3;
    if (!ok) break;
    if (strcmp(dir, "-")) strcpy(a[k].dir, dir);
    if (strcmp(id, "-")) { strcpy(a[k].id, id); strcpy(a[k].md5, md5); }
  }
  ok = ok && (p = strchr(p, '\n')) && sscanf(++p, "%lld\t%lld", &size, &mtime) == 2 && a[0].id[0] && a[0].dir[0] && a[2].dir[0];
  free(t);
  const long long ago = (long long)time(NULL) - when;
  if (!ok || ago < 0 || ago > 6 * 3600) return 0;
  // (ours. Who has looked at what, and where a video was left, isn't worth all of a sync by itself: once an hour)
  char *ours[LV_LISTS], *note = state_read("note"), full[700];
  if (lv_card_ours(&R.card, ours) != 0) { free(note); return 0; }
  int news = lv_lists_news(note, ours);
  for (int k = 0; k < LV_LISTS; k++) free(ours[k]);
  free(note);
  struct stat st;
  snprintf(full, sizeof full, "%s/" LV_RESUME, R.card.root);
  if (stat(full, &st) == 0 && (st.st_size != size || ms_of(&st) != mtime)) news |= 1 << LV_VIEWS;
  if (news & ~(1 << LV_VIEWS) || (news && ago > 3600)) return 0;
  if (ended()) return -1;
  // (Drive's)
  char q[900];
  const char *why = NULL;
  int n = snprintf(q, sizeof q, "('%s' in parents or '%s' in parents", a[0].dir, a[2].dir);
  if (a[5].dir[0]) n += snprintf(q + n, sizeof q - (size_t)n, " or '%s' in parents", a[5].dir);
  n += snprintf(q + n, sizeof q - (size_t)n, ") and trashed = false and (");
  for (int k = 0; k < NASKED; k++) n += snprintf(q + n, sizeof q - (size_t)n, "%sname = '%s'", k ? " or " : "", ASKED[k]);
  snprintf(q + n, sizeof q - (size_t)n, ")");
  if (drv_list(q, asked_in, a, &why) != 0) { trouble(why); because(why); return -1; }
  for (int k = 0; k < NASKED; k++) if (a[k].seen != (a[k].id[0] != 0)) return 0;
  return 1;
}

static void part_of(char *t, size_t cap, int n, const char *f) { const size_t k = strlen(t); if (n) { snprintf(t + k, cap - k, "%s", k ? ", " : ""); snprintf(t + strlen(t), cap - strlen(t), f, n); } }
static void tell(int ok, const LvListsDid *d) {
  char t[240] = "";
  drive.got[0] = d->added; drive.got[1] = d->changed; drive.got[2] = d->removed;
  drive.gave[0] = d->t_added; drive.gave[1] = d->t_changed; drive.gave[2] = d->t_removed;
  if (!ok) { drv_say("%s", drv_cancel ? "Sync stopped" : R.why[0] ? R.why : "The sync didn't finish"); return; }
  // (what became of the items; when it was none of them, how many files went where)
  part_of(t, sizeof t, d->added, "%d new here"); part_of(t, sizeof t, d->changed, "%d changed here"); part_of(t, sizeof t, d->removed, "%d deleted here");
  part_of(t, sizeof t, d->t_added, "%d new in Drive"); part_of(t, sizeof t, d->t_changed, "%d changed in Drive"); part_of(t, sizeof t, d->t_removed, "%d deleted in Drive");
  if (!t[0]) {
    part_of(t, sizeof t, drive.up, drive.up == 1 ? "%d file up" : "%d files up"); part_of(t, sizeof t, drive.down, drive.down == 1 ? "%d file down" : "%d files down");
    part_of(t, sizeof t, drive.here + drive.there, drive.here + drive.there == 1 ? "%d file deleted" : "%d files deleted");
  }
  if (R.no_room) drv_say("%d file%s (%lld MB) didn't fit on the memory card. All else is in step", R.no_room, R.no_room == 1 ? "" : "s", (long long)(R.no_room_n >> 20) + 1);
  else if (drive.failed) { char why[100]; drv_first_failed(why); drv_say("%d file%s didn't go through: %s", drive.failed, drive.failed == 1 ? "" : "s", why); }
  else if (t[0]) drv_say("Done: %s%s", t, drive.conflicts ? ", some kept from both sides" : "");
  else drv_say(d->sent || d->added || d->removed || d->changed || d->counts ? "Done: ratings, details and counts are in step" : "Already in step with Google Drive");
}
// (the two that all the others hang on, before anything else: that they have the same password, and which folders the files are in)
static int agree(void) {
  const char *why = NULL;
  const int kh = here("_app/key.check"), kt = there("_app/key.check");
  if (kt >= 0 && (kh < 0 || !same_in_both(kh)) && !ended()) {
    uint8_t *b = NULL;
    size_t n = 0;
    if (!R.card.has_key) { because("The vault in that folder of your Google Drive is Untraceable, this one isn't"); return -1; }
    if (bytes_of(E[kt].id, E[kt].md5, &b, &n, &why) != 0) { trouble(why); because(why); return -1; }
    const int ok = lv_check_ok(R.card.key, b, n);
    free(b);
    if (!ok) { because("The vault in your Google Drive was made with another password. Use the same password everywhere"); return -1; }
    if (down(kt, &why) != 0) { trouble(why); because(why); return -1; }
  }
  const int s = there("_app/kv/storage.json");
  if (s >= 0 && !(E[s].here && E[s].both && !strcmp(E[s].md5, E[s].bmd5)) && !(E[s].here && same_in_both(s)) && !ended() && down(s, &why) != 0) { trouble(why); because(why); return -1; }
  char p[700];
  size_t n;
  snprintf(p, sizeof p, "%s/_app/kv/storage.json", R.card.root);
  char *kv = (char *)lv_read_all(p, key_of(), &n);
  R.card.discreet = kv && strstr(kv, "\"discreet\":true");
  free(kv);
  return ended() ? -1 : 0;
}
// An Untraceable vault that's fetched: without its password nothing in it can be read. Its files as they are, the list of what's in it
// last of all; the next sync, with the vault open, puts the lists together
static int fetched(void) {
  const char *why = NULL;
  nS = 0;
  for (int k = 0; k < nE && !ended(); k++) {
    if (E[k].there && E[k].here && !same_in_both(k)) step_add(k, FILE_DOWN);
    else if (E[k].there && E[k].here) both_is(k, E[k].id, E[k].md5, E[k].size, E[k].mtime);
    else if (E[k].there && strcmp(E[k].path, "_app/key.check")) step_add(k, FILE_DOWN);
  }
  run();
  if (ended() || drive.failed || R.no_room) { if (!ended()) because("Some of its files didn't come. Fetch it again to go on"); return -1; }
  const int key = there("_app/key.check");
  if (key >= 0 && !E[key].here && down(key, &why) != 0) { trouble(why); because(why); return -1; }
  for (int j = LV_LISTS - 1; j >= 0; j--) { // (LV_INDEX is the first)
    char part[800], to[1000], md5[33];
    if (!L[j].id[0]) continue;
    snprintf(to, sizeof to, "%s/%s", R.card.root, LV_LIST[j]);
    state_path("p0", part, sizeof part);
    folders_for(part); folders_for(to);
    remove(part);
    strcpy(md5, L[j].md5);
    if (drv_down(L[j].id, part, 0, md5, &why) != 0) { trouble(why); because(why); return -1; }
    remove(to);
    if (rename(part, to) != 0) { because("The memory card can't be written to"); return -1; }
    drive.down++;
  }
  return synced_save(1);
}
static int whole(LvListsDid *did) { // (0, or -1 and R.why)
  const LvHost *h = drive_host;
  const char *why = NULL;
  pthread_t looker;
  pthread_attr_t la;
  int lost;
  char p[700], was_root[80];
  snprintf(p, sizeof p, "%s/x", R.card.root);
  folders_for(p);
  if (h && h->flush(h->u) != 0) { because("The last changes couldn't be written to the card. Nothing was synced"); return -1; }
  // (a write of a list that was cut short: that list isn't gone, it's only set aside. An open vault was mended as it was opened)
  if (!h || !h->hold(h->u, 1)) lv_vault_mend(R.card.root);
  const int mended = R.card.has_key || !lv_is_untraceable(R.card.root) ? lv_card_mend(R.card.root, key_of()) : 0;
  if (h) h->hold(h->u, 0);
  // (its lists are encrypted, and there's no key for them: is it one that's still being fetched?)
  struct stat st;
  snprintf(p, sizeof p, "%s/_app/key.check", R.card.root);
  const int locked = !R.card.has_key && stat(p, &st) == 0;
  snprintf(p, sizeof p, "%s/%s", R.card.root, LV_LIST[LV_INDEX]);
  const int empty = stat(p, &st) != 0;
  if (locked && !empty) { because("This vault is Untraceable: open it first, then sync it"); return -1; }
  if (mended != 0) { because("A list of the vault couldn't be read from the memory card. Nothing was changed"); return -1; }
  if (!locked) {
    snprintf(p, sizeof p, "%s/%s", R.card.root, LV_LIST[LV_STATE]);
    char *t = (char *)lv_read_there(p, key_of(), NULL, &lost);
    R.new_from = lv_fold_next(t);
    free(t);
  }
  // (the card's looked through while Drive's asked: a second or more for thousands of files)
  drv_say("Looking in your Google Drive…");
  const int before = synced_load();
  int made = 0;
  if (!R.root_id[0] && drv_sync_flags & DRIVE_AUTO) { drive.idle = 2; because("This vault hasn't been synced with Google Drive yet"); return -1; }
  if (!R.root_id[0] && drv_sync_flags & DRIVE_MAKE && !(drv_sync_flags & DRIVE_SURE)) {
    char other[600], when[20], t[200];
    if (drive_goes_with(drv_sync_folder, other, sizeof other, when) && strcmp(other, R.card.root) && lv_is_vault(other)) {
      snprintf(t, sizeof t, "“%s” in your Google Drive goes with the vault “%.60s”. Synced with this one too, the two become one", drv_sync_folder, name_of(other));
      because(t);
      drive.ask = 3;
      return -1;
    }
  }
  ups_load();
  snprintf(was_root, sizeof was_root, "%s", R.root_id);
  if (before) R.root_id[0] = 0;
  W.trashed = lv_trashed;
  pthread_attr_init(&la);
  pthread_attr_setstacksize(&la, 256 * 1024);
  const int looking = pthread_create(&looker, &la, walk_main, NULL) == 0;
  pthread_attr_destroy(&la);
  if (!looking) walk("", 0);
  int r = drv_root(drv_sync_folder, R.root_id, 0, &why);
  if (r == 1 && drv_sync_flags & DRIVE_MAKE && (r = drv_make_folder(drv_sync_folder, "root", R.root_id, sizeof R.root_id, &why)) == 0) {
    made = 1;
    ups_none();
    snprintf(root_ours, sizeof root_ours, "%s", R.root_id);
    ups_write(NULL);
  }
  if (r == 1) drive.idle = drv_sync_flags & DRIVE_AUTO ? 2 : 0; // (the folder has been deleted: by itself, all of the vault isn't put there again)
  if (r == 1) { char t[200]; snprintf(t, sizeof t, "There's no “%s” folder in your Drive yet: sync it from the PC first", drv_sync_folder); because(t); }
  if (r < 0) { trouble(why); because(why); }
  int all = r == 0 ? listed() : -1;
  if (all == 0 && root_twin()) { // (the older one of them is the one, on every device)
    R.root_id[0] = 0;
    all = drv_root(drv_sync_folder, R.root_id, 0, &why);
    if (all != 0) { trouble(why); because(why); }
  }
  if (all != 0) W.off = 1;
  if (all == 0) drv_say("Looking at the vault on the memory card…");
  if (looking) pthread_join(looker, NULL);
  if (all != 0 || drv_cancel) return -1;
  if (W.lost) { if (W.lost == 1) no_mem(); because(NO_READING); return -1; }
  walked();
  if (up_root[0] && strcmp(up_root, R.root_id) && !made) ups_none();
  if (strcmp(was_root, R.root_id) || (before && !ours_it_is())) { // (another folder, or a new one, or another vault's: nothing is known of what both had, so nothing is deleted this time)
    for (int k = 0; k < nE; k++) if (E[k].both) smap_put(&elsewhere, E[k].bid, 1);
    for (int k = 0; k < LV_LISTS && strcmp(was_root, R.root_id); k++) {
      const char *id = list_id[k][0] && smap_get(&ups, LV_LIST[k]) < 0 ? keep(&words, list_id[k]) : NULL;
      if (id) { smap_put(&elsewhere, id, 1); list_id[k][0] = 0; }
    }
    forget(1);
  }
  if (R.oom || nodes_in(1) != 0) return -1;
  for (int k = 0; k < LV_LISTS; k++) {
    const int n = smap_get(&ups, LV_LIST[k]);
    for (int j = 0; j < nT; j++) if (T[j].k == -1 - k && (!strcmp(T[j].id, list_id[k]) || (n >= 0 && !strcmp(T[j].id, U[n].id)))) { is_mine(T[j].id); T[j].mine = 1; }
    if (list_which(k, 0, &why) != 0) { trouble(why); because(why); return -1; }
    if (strcmp(at5[k], L[k].md5)) R.lists_known = 0;
  }
  char *note = state_read("note");
  if (!L[LV_INDEX].id[0] && (lv_lists_had(note) || !R.first)) forget(0); // (someone has emptied the folder: no device ever takes that list away)
  free(note);
  if (!L[LV_INDEX].id[0] && !(drv_sync_flags & DRIVE_MAKE)) { because("There's no vault in that folder of your Google Drive yet: sync it from the PC first"); return -1; }
  R.room = room_on(R.card.root);
  drv_say("Syncing…");
  if (!R.card.has_key && there("_app/key.check") >= 0) {
    if (empty) return fetched();
    because("The vault in that folder of your Google Drive is Untraceable, this one isn't");
    return -1;
  }
  if (agree() != 0) return -1;
  drv_say("Putting the lists together…");
  if (lists(0, did) != 0) return -1;
  LvListsDid more;
  drv_say("Syncing…");
  if (files(did) != 0) return -1;
  drv_say("Finishing…");
  if (lists(1, &more) != 0) { lv_lists_over(&more); return -1; }
  free(did->index); free(did->gone);
  did->index = more.index; did->gone = more.gone;
  did->added += more.added; did->removed += more.removed; did->changed += more.changed; did->counts += more.counts;
  did->t_added += more.t_added; did->t_removed += more.t_removed; did->t_changed += more.t_changed; did->sent += more.sent;
  if (gone_here(did) != 0) return -1;
  for (int k = 0; k < nE; k++) if (E[k].both && !E[k].here && !E[k].there) both_not(k);
  if (!drive.failed) { twins_go(); root_goes(); }
  places_noted();
  if (synced_save(1) != 0) return -1;
  if (R.full) { because(FULL); return -1; } // (all else is in step)
  nU = 0;
  if (!made) root_ours[0] = 0; // (else it's to be known at the next one still, when all of Drive's lists tell of it)
  ups_write(NULL);
  if (!drive.failed) state_sweep(is_part, NULL);
  if (!drive.failed && !R.no_room) step_noted();
  return 0;
}
void drv_sync(void) {
  LvListsDid did = {0};
  memset(&R, 0, sizeof R);
  memset(&A, 0, sizeof A);
  memset(at5, 0, sizeof at5);
  memset(list_id, 0, sizeof list_id);
  memset(L, 0, sizeof L);
  napps = 0;
  C.n = 0; C.at = drv_now();
  by_path = by_dir = (SMap)SMAP_OF(1);
  folders = ups = put_by = went = elsewhere = (SMap)SMAP_OF(0);
  up_root[0] = root_ours[0] = 0;
  R.saved = drv_now();
  R.room = -1;
  snprintf(R.card.root, sizeof R.card.root, "%s", drv_sync_root);
  R.card.has_key = drv_sync_has_key;
  memcpy(R.card.key, drv_sync_key, sizeof R.card.key);
  R.card.host = drive_host;
  drv_patient(drv_sync_flags & DRIVE_AUTO ? 15000 : 600000);
  A.m = lv_many_new(FLY);
  A.f = calloc(FLY, sizeof *A.f);
  if (A.m) lv_many_set_later(A.m, 1);
  drv_ids_over();
  const int same = drv_sync_flags & DRIVE_AUTO ? nothing_new() : 0;
  if (!same) state_drop("step"); // (until this one's through)
  const int ok = same > 0 || (same == 0 && whole(&did) == 0);
  if (same > 0) drive.idle = 1;
  if (!ok && nE && R.dirty && R.root_id[0]) synced_save(0); // (what's done stays known)
  tell(ok, &did);
  if (ok) { drv_synced_at(); folder_is_ours(); }
  if (ok && !same && drive_favs_state != 1 && drive_favs_state != 2) { // (the favourites too, after the vault; not while the last ones are being taken in)
    const char *why = NULL;
    drive_favs_state = 1;
    const int r = drv_favs_work(&why);
    drv_favs_after(r, why);
  }
  lv_lists_over(&did);
  lv_many_free(A.m);
  free(A.f); free(E); free(S); free(U); free(D); free(N); free(own); free(V); free(W.l); free(T);
  T = NULL; nT = capT = 0;
  E = NULL; S = NULL; U = NULL; D = NULL; N = NULL; own = NULL; V = NULL;
  nK = 0;
  nE = capE = nS = capS = nU = capU = nD = capD = nN = capN = nown = nV = capV = 0;
  smap_free(&by_path); smap_free(&by_dir); smap_free(&folders); smap_free(&ups); smap_free(&put_by); smap_free(&went); smap_free(&elsewhere);
  let_go(&words); let_go(&nwords); let_go(&W.words);
  memset(&W, 0, sizeof W);
  memset(R.card.key, 0, sizeof R.card.key);
  memset(drv_sync_key, 0, sizeof drv_sync_key);
  drv_ids_over();
  drv_file_is("");
  drv_now_is(ok ? DRV_DONE : DRV_FAILED);
}
int drive_has_manifest(const char *root) {
  char p[800];
  struct stat st;
  snprintf(p, sizeof p, "%s/" STATE "/synced", root);
  if (stat(p, &st) == 0) return 1;
  old_manifest(root, p, sizeof p);
  return stat(p, &st) == 0;
}
