// The lists of a vault that two devices have both changed, made one: what a Google Drive sync does with index.csv,
// views.csv, the sync logs and the next number, so that neither device's are ever written over the other's. The same rules
// as the PC's fold (vaultsync.rs; lv_vault_merge_conflicts in vault.c), and besides, where it's known, what both had after
// the last sync: who changed a thing is plain then.
//  - An item deleted on either side stays out, one that only one of them has stays in.
//  - Of each detail the change made last counts (the edit log); one only one of them has changed is that one's.
//  - Counts: what each side counted since the last sync, together; not knowing that, the larger.
//  - Two items with one number (both devices saved something since the last sync): ours gets the next free one.
// Text in, text out: no file is opened here, so tests/fold_test.c can try it with thousands of made-up vaults.
#pragma once
#include "vault.h"

enum { LV_INDEX, LV_VIEWS, LV_DELETED, LV_EDITS, LV_STATE, LV_LISTS };
extern const char *const LV_LIST[LV_LISTS]; // (their paths in the vault)

// (a file: on this card; in Drive; on both after the last sync; in Drive there's one that's another item's, under this
//  name or with this number: something else than what's here, that this vault never had)
enum { FOLD_HERE = 1, FOLD_THERE = 2, FOLD_STEP = 4, FOLD_OTHER = 8 };
typedef struct {
  const char *ours[LV_LISTS], *theirs[LV_LISTS]; // (NULL: there's none)
  const char *was[2];                            // (index.csv and views.csv as both had them after the last sync. NULL: not known)
  int (*file)(void *u, const char *rel, const char *uid); // (what's known of the file at this path in the vault; uid: of any file of that item's, wherever it is, when there's none at the path. NULL: nothing is)
  void *u;
  int synced;   // (1: this vault was in step with Drive before, so that a file without FOLD_STEP never went there)
  int discreet;
  long top;     // (the highest number among the files' names on either side)
} LvFoldIn;
// An item of ours that's to have another number: its id, and the new one; its cells that change with it (NULL: as it is),
// and the files that do, "from\x01to\n" each, paths in the vault, its own first
typedef struct { char id[40], nid[40], uid[24], nuid[24], *file, *thumb, *clip, *stream, *moves; } LvRenum;
typedef struct {
  char *text[LV_LISTS];                // (as each is to be on both sides. NULL: there's none on either)
  int here[LV_LISTS], there[LV_LISTS]; // (1: ours isn't that yet; theirs isn't)
  int added, gone, changed, counts;    // (what's new for us: items that come, go, have other details, other counts)
  int t_added, t_gone, t_changed;      // (and for them)
  LvRenum *num; int nnum;              // (these are to have their new numbers first: then nothing else is told, and it's asked again)
} LvFolded;
int lv_fold(const LvFoldIn *in, LvFolded *out); // (0; -1: no memory for it, -2: one of them isn't a vault's list)
void lv_fold_free(LvFolded *f);
// The new numbers into the lists themselves, each malloc'd: for a vault that isn't open. 0, or -1 (as they were)
int lv_fold_renumber(char *text[LV_LISTS], const LvRenum *r, int n);
// Every file an index.csv names: each item's own (its uid with it), then its thumbnail, clip and the like (uid NULL). 0, or -1
int lv_fold_files(const char *index, int discreet, void (*each)(void *u, const char *rel, const char *uid), void *u);

// What's to be done to the vault in memory to get from one index.csv and views.csv to the next: by the items' ids, and
// each detail only if it's still what it was, so what's changed in the app meanwhile stays.
typedef struct { const char *id, *col, *was, *now; } LvTakeCell;
typedef struct { const char *id, *uid, *last, *last_like; long long views, likes; double secs; } LvTakeCount; // (how many more)
typedef struct {
  LvCsv from, to, vfrom, vto; // (all the words lie in these)
  LvTakeCell *cell; int ncell;
  LvTakeCount *count; int ncount;
  int *add, nadd;             // (rows of to)
  char **path;                // (each one's file, malloc'd; NULL: it isn't here (yet). Whoever asked for this puts them in)
  long long *bytes;           // (and its size)
  const char **gone; int ngone;
} LvTake;
int lv_take_make(LvTake *t, const char *from, const char *to, const char *vfrom, const char *vto); // (0, or -1. to NULL: nothing)
void lv_take_free(LvTake *t);
