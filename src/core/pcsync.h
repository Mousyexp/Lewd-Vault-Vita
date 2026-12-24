// What the desktop app sends when it syncs over Wi-Fi (POST /sync/apply, screens/wifi_sync.c): what changed there,
// already worked out for this vault. Read apart from the vault, on whichever thread it came in on; the changes are
// then made a few at a time on the vault's own thread, so thousands of them never hold the screen up.
//   {"edits": [[id, column, value], ...], "views": [[id, views, last, likes, last_like, seconds], ...],
//    "resume": [[id, seconds in, at], ...], "delete": [id, ...], "favs": "favorites.tsv's text"}
#pragma once
#include "vault.h"

typedef struct { const char *id, *col, *val; } LvPcEdit;
typedef struct { const char *id, *last, *last_like; long long views, likes; double secs; } LvPcCount;
typedef struct { const char *id; int t; double at; } LvPcPlace;
typedef struct {
  char *text; // (every string below is in it)
  LvPcEdit *edit; int nedits;
  LvPcCount *count; int ncounts;
  LvPcPlace *place; int nplaces;
  const char **gone; int ngone;
  const char *favs; // (NULL: none sent)
  LvIds ids;
  int at;            // (how far lv_pc_apply is)
  int edits, counts; // (made so far)
  int bad;           // (1: there was no memory for some of it. Left undone, not said to be done)
} LvPcSent;

// text (n bytes and a 0, malloc'd) is its from now on. 0, or -1: not JSON, or no memory; free it either way.
int lv_pc_read(LvPcSent *s, char *text, size_t n);
void lv_pc_free(LvPcSent *s);
// The next few of the details and the counts into the vault (each detail noted in edits.csv, as made now): 1 while
// there are more.
int lv_pc_apply(LvPcSent *s, LvVault *v, int most);
// The items deleted there, flagged for lv_vault_remove (one byte an item, malloc'd; NULL: none of them here).
unsigned char *lv_pc_drop(LvPcSent *s, const LvVault *v);
