// The lists' part of a Drive sync: see lists.h.
#include "lists.h"
#include "smap.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NONE "none" // (there's none of it in Drive)
// agreed: Drive's version that ours holds all of ("": not known). taking: the one that's being put into ours, which were
// before then and after once it's in. up: ours on its way there. same: ours, when it says just what agreed does (0: it
// doesn't, or isn't known to). id: the file in Drive that this is all about; made: this device made it, as there was none.
// (Two devices may make one each at the same moment. Another file counts then, sooner or later, on one of the two: what both
//  had is what there was before)
typedef struct { char agreed[33], taking[33], up[33]; uint64_t before, after, same; char id[80]; int made, none; } Line; // (none: there was none the last time, on either side)
#define MINE 4
// (mine: the numbers that were taken in Drive for what's new here, and isn't there yet. any: there's been a sync before, or
//  half of one. said: our log of deletions as it was sent last, or taken in: that these were deleted is known elsewhere, and
//  has to stay said, whatever has become of that file since)
typedef struct { Line l[LV_LISTS]; long mine[MINE][2]; int nmine, any; char said[33]; } Note;

static uint64_t sum(const char *t) { const uint64_t h = t ? lv_hash64(t) : 1; return h ? h : 1; }
static const char *dash(const char *s) { return *s ? s : "-"; }
static void note_of(const char *t, Note *n) {
  memset(n, 0, sizeof *n);
  const char *p = t;
  int ok = t && !strncmp(t, "lists 1\n", 8);
  for (int k = 0; ok && k < LV_LISTS; k++) {
    Line *l = &n->l[k];
    p = strchr(p, '\n');
    ok = p && sscanf(++p, "%32s %32s %32s %" SCNx64 " %" SCNx64 " %" SCNx64 " %79s %d", l->agreed, l->taking, l->up, &l->before, &l->after, &l->same, l->id, &l->made) == 8;
    char *const w[4] = {l->agreed, l->taking, l->up, l->id};
    for (int j = 0; j < 4; j++) if (!strcmp(w[j], "-")) *w[j] = 0;
  }
  ok = ok && (p = strchr(p, '\n')) && sscanf(++p, "said %32s", n->said) == 1;
  if (!strcmp(n->said, "-")) n->said[0] = 0;
  for (p = ok ? strchr(p, '\n') : NULL; p && n->nmine < MINE && sscanf(++p, "mine %ld %ld", &n->mine[n->nmine][0], &n->mine[n->nmine][1]) == 2; p = strchr(p, '\n')) n->nmine++;
  if (!ok) memset(n, 0, sizeof *n); // (none, or not to be read: nothing's known, and then nothing's taken for granted)
  n->any = t != NULL;
}
static void note_read(const LvListsDo *d, Note *n) { char *t = d->note(d->u); note_of(t, n); free(t); }
int lv_lists_news(const char *note, char *const ours[LV_LISTS]) {
  Note n;
  int news = 0;
  note_of(note, &n);
  for (int k = 0; k < LV_LISTS; k++) {
    const Line *l = &n.l[k];
    if (!l->agreed[0] || l->taking[0] || l->up[0] || l->same != sum(ours[k])) news |= 1 << k;
  }
  return news;
}
static int note_write(const LvListsDo *d, Note *n) {
  n->any = 1;
  char t[LV_LISTS * 260 + MINE * 50 + 70];
  int at = sprintf(t, "lists 1\n");
  for (int k = 0; k < LV_LISTS; k++) {
    const Line *l = &n->l[k];
    at += sprintf(t + at, "%s %s %s %" PRIx64 " %" PRIx64 " %" PRIx64 " %s %d\n", dash(l->agreed), dash(l->taking), dash(l->up), l->before, l->after, l->same, dash(l->id), l->made);
  }
  at += sprintf(t + at, "said %s\n", dash(n->said));
  for (int k = 0; k < n->nmine; k++) at += sprintf(t + at, "mine %ld %ld\n", n->mine[k][0], n->mine[k][1]);
  return d->note_is(d->u, t);
}
// What the note says of a sync that broke off, settled by what's there now: 1, what this list was when both had it isn't known for sure
static int settle(Line *l, const char *now, const char *ours) {
  int unsure = 0;
  if (l->up[0]) {
    if (!strcmp(l->up, now)) { strcpy(l->agreed, l->up); l->same = 0; } // (it got there)
    else if (strcmp(l->agreed, now)) unsure = 1; // (another device has been at it since: did ours get there before that?)
    l->up[0] = 0;
  }
  if (l->taking[0]) {
    const uint64_t s = sum(ours);
    if (s == l->after) { strcpy(l->agreed, l->taking); l->same = 0; } // (it's all in)
    else if (s != l->before) unsure = 1; // (some of it, maybe, or ours has been changed since)
    l->taking[0] = 0;
  }
  if (unsure) { l->agreed[0] = 0; l->same = 0; }
  return !l->agreed[0];
}
static void drop(char *t[], int n) { for (int k = 0; k < n; k++) { free(t[k]); t[k] = NULL; } }
int lv_lists_had(const char *note) {
  char v[34];
  const char *p = note && !strncmp(note, "lists 1\n", 8) ? note + 8 : NULL;
  return p && sscanf(p, "%33s", v) == 1 && strcmp(v, "-") && strcmp(v, NONE);
}
// (Drive's, as text: what's kept of it, or fetched, and kept before anything's done with it)
static int texts(const LvListsDo *d, char now[LV_LISTS][33], char *t[LV_LISTS]) {
  for (int k = 0; k < LV_LISTS; k++) {
    if (t[k] || !strcmp(now[k], NONE) || (t[k] = d->kept(d->u, k, now[k]))) continue;
    const int r = d->fetch(d->u, k, now[k], &t[k]);
    if (r == 1) return 1;
    if (r != 0 || !t[k]) return LISTS_STOPPED;
    const char *one[LV_LISTS] = {0};
    one[k] = t[k];
    const int odd = lv_fold_odd(one);
    if (odd) return odd == -1 ? LISTS_STOPPED : LISTS_ODD_THERE;
    if (d->keep(d->u, k, now[k], t[k]) != 0) return LISTS_STOPPED;
  }
  return 0;
}
static int what_is_there(const LvListsDo *d, char now[LV_LISTS][33]) {
  if (d->theirs(d->u, now) != 0) return -1;
  for (int k = 0; k < LV_LISTS; k++) if (!now[k][0]) strcpy(now[k], NONE);
  return 0;
}
// (which files those are. Another one than the last time: what's noted is of one that doesn't count any more)
static void which_files(const LvListsDo *d, Note *n) {
  char id[LV_LISTS][80] = {{0}};
  if (!d->whose) return;
  d->whose(d->u, id);
  for (int k = 0; k < LV_LISTS; k++) {
    Line *l = &n->l[k];
    if (id[k][0] && l->id[0] && strcmp(id[k], l->id)) {
      strcpy(l->agreed, l->made ? NONE : "");
      l->taking[0] = l->up[0] = 0; l->before = l->after = l->same = 0;
      l->made = 0;
    }
    if (id[k][0]) snprintf(l->id, sizeof l->id, "%s", id[k]);
  }
}
static void they_are(LvListsDid *did, char *t[LV_LISTS]) { // (these are ours now: the two that the files go by)
  free(did->index); free(did->gone);
  did->index = t[LV_INDEX]; did->gone = t[LV_DELETED];
  t[LV_INDEX] = t[LV_DELETED] = NULL;
}

// These of ours to Drive (which: a bit for each): 0, 1 one of Drive's has changed meanwhile, or -1. now: Drive's, and then ours
static int ours_up(const LvListsDo *d, LvListsDid *did, Note *n, const LvFolded *f, char now[LV_LISTS][33], int which) {
  // (the logs first: a row's never missing there without the word that it was deleted)
  static const int ORDER[LV_LISTS] = {LV_DELETED, LV_EDITS, LV_INDEX, LV_VIEWS, LV_STATE};
  char then[LV_LISTS][33], up[LV_LISTS][33] = {{0}};
  for (int k = 0; k < LV_LISTS; k++)
    if (which >> k & 1 && (d->pack(d->u, k, f->text[k], up[k]) != 0 || d->keep(d->u, k, up[k], f->text[k]) != 0)) return -1;
  if (what_is_there(d, then) != 0) return -1;
  for (int k = 0; k < LV_LISTS; k++) if (strcmp(then[k], now[k])) return 1;
  for (int k = 0; k < LV_LISTS; k++) strcpy(n->l[k].up, up[k]);
  if (note_write(d, n) != 0) return -1;
  for (int j = 0; j < LV_LISTS; j++) {
    const int k = ORDER[j];
    Line *l = &n->l[k];
    if (!l->up[0]) continue;
    if (d->send(d->u, k, l->up) != 0) return -1;
    if (k == LV_DELETED) strcpy(n->said, l->up);
    if (!strcmp(now[k], NONE)) { l->id[0] = 0; l->made = l->none; } // (a new file)
    strcpy(l->agreed, l->up);
    strcpy(now[k], l->up);
    l->up[0] = 0;
    l->same = sum(f->text[k]);
    did->sent++;
  }
  which_files(d, n);
  return note_write(d, n);
}

// Once through: 0 done, 1 Drive's changed while it was at it, or something was deleted here (from the start, then), or why not
static int once(const LvListsDo *d, int send, LvListsDid *did, Note *n) {
  char now[LV_LISTS][33], *ours[LV_LISTS] = {0}, *theirs[LV_LISTS] = {0}, *was[3] = {0};
  LvFolded f;
  memset(&f, 0, sizeof f);
  int r = LISTS_STOPPED, news = 0, same = 1, unsure[LV_LISTS], here = 0;
  if (what_is_there(d, now) != 0) return r;
  if (n->l[LV_DELETED].up[0]) strcpy(n->said, n->l[LV_DELETED].up);
  which_files(d, n);
  for (int k = 0; k < LV_LISTS; k++) news |= strcmp(now[k], n->l[k].agreed) && strcmp(now[k], n->l[k].up);
  if (news && (r = texts(d, now, theirs)) != 0) goto out;
  r = LISTS_STOPPED;
  // (from here on whatever's saved into this vault has a number that nothing there has: what's folded below stays right)
  long top = lv_fold_top((const char *const *)theirs);
  if (d->top > top) top = d->top;
  if (d->raise(d->u, top + 1) != 0 || d->ours(d->u, ours) != 0) goto out;
  if (n->l[LV_STATE].up[0] && strcmp(n->l[LV_STATE].up, now[LV_STATE]) && n->nmine) n->nmine--; // (the numbers that were to be taken with it: they weren't, for all that's known)
  for (int k = 0; k < LV_LISTS; k++) {
    unsure[k] = settle(&n->l[k], now[k], ours[k]);
    same &= !strcmp(now[k], n->l[k].agreed) && n->l[k].same == sum(ours[k]);
  }
  if (same) { they_are(did, ours); r = 0; goto out; } // (nothing new on either side)
  if (!news && (r = texts(d, now, theirs)) != 0) goto out;
  r = LISTS_STOPPED;
  for (int k = 0; k < LV_DELETED; k++) // (what both had: LV_INDEX, LV_VIEWS)
    if (!unsure[k] && strcmp(n->l[k].agreed, NONE) && !(was[k] = d->kept(d->u, k, n->l[k].agreed))) unsure[k] = 1;
  if (n->said[0]) was[LV_DELETED] = d->kept(d->u, LV_DELETED, n->said);
  for (int go = 0;; go++) {
    LvFoldIn in = {.was = {was[0], was[1], was[2]}, .unsure = unsure[LV_VIEWS], .file = d->file, .u = d->u, .synced = d->synced || n->any, .discreet = d->discreet, .top = top, .mine = n->mine, .nmine = n->nmine};
    for (int k = 0; k < LV_LISTS; k++) { in.ours[k] = ours[k]; in.theirs[k] = theirs[k]; }
    const int q = lv_fold(&in, &f);
    if (q != 0) { r = q == -2 ? LISTS_ODD_HERE : LISTS_STOPPED; goto out; } // (Drive's have been looked at)
    if (!f.nnum) break;
    const int ok = go == 4 ? 1 : d->renumber(d->u, f.num, f.nnum) == 0 ? 0 : LISTS_STOPPED; // (four times over: things are being saved here as fast as this goes. From the start)
    lv_fold_free(&f);
    drop(ours, LV_LISTS);
    if (ok != 0) { r = ok; goto out; }
    if (d->ours(d->u, ours) != 0) goto out;
  }
  if (d->may && (f.gone || f.t_gone) && d->may(d->u, f.gone, f.had, f.t_gone, f.t_had) != 0) { r = LISTS_NO; goto out; }
  // theirs into ours
  for (int k = 0; k < LV_LISTS; k++) here |= f.here[k];
  if (here) {
    for (int k = 0; k < LV_LISTS; k++) {
      Line *l = &n->l[k];
      if (!strcmp(now[k], l->agreed)) continue;
      strcpy(l->taking, now[k]);
      l->before = sum(ours[k]);
      l->after = f.here[k] ? sum(f.text[k]) : l->before;
    }
    if (note_write(d, n) != 0 || d->take(d->u, ours, &f) != 0) goto out;
  }
  for (int k = 0; k < LV_LISTS; k++) {
    Line *l = &n->l[k];
    l->none = !strcmp(l->agreed, NONE);
    strcpy(l->agreed, now[k]);
    l->taking[0] = l->up[0] = 0; l->before = l->after = 0;
    l->same = f.there[k] ? 0 : sum(f.here[k] ? f.text[k] : ours[k]);
  }
  if (!f.there[LV_DELETED]) strcpy(n->said, strcmp(now[LV_DELETED], NONE) ? now[LV_DELETED] : ""); // (Drive's says all that ours does)
  if (note_write(d, n) != 0) goto out;
  did->added += f.added; did->removed += f.gone; did->changed += f.changed; did->counts += f.counts;
  // ours to Drive. The next number before all else: the ones up to it are ours then
  if (f.there[LV_STATE] && f.text[LV_STATE]) {
    if (n->nmine == MINE) { memmove(n->mine, n->mine + 1, (MINE - 1) * sizeof *n->mine); n->nmine--; }
    const long from = lv_fold_next(theirs[LV_STATE]);
    n->mine[n->nmine][0] = from; n->mine[n->nmine++][1] = lv_fold_next(f.text[LV_STATE]);
    if ((r = ours_up(d, did, n, &f, now, 1 << LV_STATE)) != 0) { if (r == 1) n->nmine--; goto out; }
    r = LISTS_STOPPED;
  }
  int which = 0;
  for (int k = 0; send && k < LV_LISTS; k++) if (k != LV_STATE && f.there[k] && f.text[k]) which |= 1 << k;
  if (which) {
    if (f.text[LV_INDEX] && d->ready(d->u, f.text[LV_INDEX]) != 0) goto out;
    // (one that's been deleted since has no file there: a list with it would bring it back)
    char *after[LV_LISTS] = {0};
    const int whole = d->ours(d->u, after) != 0 ? -1 : lv_fold_all_in(ours[LV_INDEX], after[LV_INDEX]);
    drop(after, LV_LISTS);
    if (whole != 1) { if (!whole) r = 1; goto out; }
    if ((r = ours_up(d, did, n, &f, now, which)) != 0) goto out;
    r = LISTS_STOPPED;
    did->t_added += f.t_added; did->t_removed += f.t_gone; did->t_changed += f.t_changed;
  }
  if (send && n->nmine) { n->nmine = 0; if (note_write(d, n) != 0) goto out; } // (all that had them is there)
  for (int k = 0; k < LV_LISTS; k++) if (k != LV_DELETED || !n->said[0] || !strcmp(n->said, n->l[k].agreed)) d->sweep(d->u, k, n->l[k].agreed);
  they_are(did, f.text);
  r = 0;
out:
  lv_fold_free(&f);
  drop(ours, LV_LISTS); drop(theirs, LV_LISTS); drop(was, 3);
  return r;
}
int lv_lists_sync(const LvListsDo *d, int send, LvListsDid *did) {
  memset(did, 0, sizeof *did);
  Note n;
  note_read(d, &n);
  int r = 1;
  while (r == 1 && did->rounds++ < 5) r = once(d, send, did, &n);
  if (r != 0) { free(did->index); free(did->gone); did->index = did->gone = NULL; }
  return r == 1 ? LISTS_BUSY : r;
}
void lv_lists_over(LvListsDid *did) { free(did->index); free(did->gone); memset(did, 0, sizeof *did); }

// ---- the vault's other files ----
struct LvSaid { SMap paths, items, names; char **own; int n, cap, oom; int (*there_is)(void *u, const char *rel); void *u; }; // (names: of the files that lie in another folder than their row says)
enum { ITS_FILE = 1, ITS_NAME, NO_FILE, DELETED }; // (items, by number: its file's on one side; it is, in another folder; it isn't; it was deleted)
static const char *said_keep(LvSaid *s, const char *t) {
  if (s->n == s->cap) {
    const int c = s->cap ? s->cap * 2 : 256;
    char **o = realloc(s->own, (size_t)c * sizeof *o);
    if (!o) { s->oom = 1; return NULL; }
    s->own = o; s->cap = c;
  }
  char *k = strdup(t);
  if (!k) s->oom = 1; else s->own[s->n++] = k;
  return k;
}
static void said_path(void *u, const char *rel, const char *uid) {
  LvSaid *s = u;
  const char *k = smap_get(&s->paths, rel) < 0 ? said_keep(s, rel) : NULL, *name = k ? strrchr(k, '/') : NULL;
  if (k && smap_put(&s->paths, k, 1) != 0) s->oom = 1;
  if (!uid || strspn(uid, "0123456789") != strlen(uid)) return;
  char n[24];
  snprintf(n, sizeof n, "%ld", strtol(uid, NULL, 10));
  if (smap_get(&s->items, n) >= 0 || !(k = said_keep(s, n))) return;
  const int is = s->there_is(s->u, rel);
  if (smap_put(&s->items, k, is == 1 ? ITS_FILE : is == 2 && name ? ITS_NAME : NO_FILE) != 0) s->oom = 1;
  if (is == 2 && name && smap_get(&s->names, name + 1) < 0 && smap_put(&s->names, name + 1, 1) != 0) s->oom = 1;
}
LvSaid *lv_said(const char *index, const char *gone, int discreet, int (*there_is)(void *u, const char *rel), void *u) {
  LvSaid *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  int rows = 16, dead = 16;
  for (const char *p = index; p && (p = strchr(p, '\n')); p++) rows++;
  for (const char *p = gone; p && (p = strchr(p, '\n')); p++) dead++;
  s->there_is = there_is; s->u = u;
  int bad = smap_init(&s->paths, rows * 3, 1) != 0 || smap_init(&s->items, rows + dead, 0) != 0 || smap_init(&s->names, 16, 1) != 0;
  if (!bad && index) bad = lv_fold_files(index, discreet, said_path, s) != 0;
  LvCsv c;
  if (!bad && gone && *gone) {
    lv_oom = 0;
    lv_csv_parse(gone, &c);
    bad = lv_oom;
    lv_oom = 0;
    int uid = -1;
    for (int k = 0; c.nrows && k < c.ncells[0]; k++) if (!strcmp(c.rows[0][k], "uid")) uid = k;
    for (int r = 1; r < c.nrows && uid >= 0 && !s->oom; r++) {
      const long n = uid < c.ncells[r] ? strtol(c.rows[r][uid], NULL, 10) : 0;
      char t[24];
      snprintf(t, sizeof t, "%ld", n);
      const char *k = n > 0 && smap_get(&s->items, t) < 0 ? said_keep(s, t) : NULL;
      if (k && smap_put(&s->items, k, DELETED) != 0) s->oom = 1;
    }
    lv_csv_free(&c);
  }
  if (bad || s->oom) { lv_said_free(s); return NULL; }
  return s;
}
void lv_said_free(LvSaid *s) {
  if (!s) return;
  for (int k = 0; k < s->n; k++) free(s->own[k]);
  free(s->own);
  smap_free(&s->paths); smap_free(&s->items); smap_free(&s->names);
  free(s);
}
long lv_file_number(const char *rel, int *helper) {
  static const char *const helpers[4] = {"_app/thumbs/", "_app/clips/", "_app/streams/", "_app/audio/"};
  const char *name = strrchr(rel, '/');
  *helper = 0;
  if (!name++) return 0;
  for (int k = 0; k < 4; k++) *helper |= !strncmp(rel, helpers[k], strlen(helpers[k])) && rel + strlen(helpers[k]) == name;
  if (*helper) { // (000123.jpg)
    const size_t d = strspn(name, "0123456789");
    return d >= 6 && d <= 9 && name[d] == '.' ? strtol(name, NULL, 10) : 0;
  }
  return strncmp(rel, "_app/", 5) && strchr(rel, '/') == name - 1 && !strstr(name, " (from Drive)") ? lv_name_number(name) : 0;
}
int lv_said_of(const LvSaid *s, const char *rel) {
  const int wanted = smap_get(&s->paths, rel) >= 0 ? FILE_WANTED : 0;
  int helper;
  const long n = lv_file_number(rel, &helper);
  if (!n) return wanted;
  char t[24];
  snprintf(t, sizeof t, "%ld", n);
  const int is = smap_get(&s->items, t);
  if (wanted) return FILE_WANTED | FILE_OF_ITEM;
  if (is == ITS_NAME && !helper) return FILE_OF_ITEM | (smap_get(&s->names, strrchr(rel, '/') + 1) >= 0 ? FILE_WANTED : FILE_OVER);
  if (is == DELETED || (is == ITS_FILE && !helper)) return FILE_OF_ITEM | FILE_OVER;
  return FILE_OF_ITEM | (is == NO_FILE && !helper ? FILE_WANTED : 0); // (its own isn't anywhere: this one will do)
}
int lv_file_act(int here, int there, int step, int new_here, int new_there, int said) {
  if (here && there) {
    if (said & FILE_OVER) return FILE_AWAY;
    return !step || (new_here && new_there) ? FILE_TWO : new_here ? FILE_UP : new_there ? FILE_DOWN : FILE_FINE;
  }
  if (here) return (said & FILE_OVER) || (step && !new_here && !(said & FILE_WANTED)) ? FILE_GONE_THERE : FILE_UP; // (one that the lists have still is only missing there)
  if (!there) return FILE_FINE;
  if (step && !new_there && !(said & FILE_WANTED)) return FILE_GONE_HERE;
  // (an item's file that no list has: another device is in the middle of a sync, and its lists come after; or it's a
  //  deleted one's. Fetched here ahead of its row, it would be in the way of ours with that number)
  return (said & FILE_OF_ITEM) && !(said & FILE_WANTED) ? FILE_LEFT : FILE_DOWN;
}
