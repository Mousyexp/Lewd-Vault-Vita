// A vault's five lists (fold.h) as they lie on this card, and in memory while the vault's open in the app: read and changed
// for a sync with Google Drive (lists.h), with nothing getting lost of what's saved, edited, looked at or deleted meanwhile.
// To the open vault it's done as the app changes it itself: in memory, a little at a time and where the app says, and the
// app's writer writes the lists; index.csv is never written here under an open vault, nor is that read anew.
#pragma once
#include "fold.h"

// What the app does for it (drive.c's sync; tests/drive_test.c is an app too)
typedef struct {
  void *u;
  int (*hold)(void *u, int on);  // nobody else writes a list on the card, or gives out a number, until it's let go of. 1: the vault is open in the app; 0: it isn't, and won't be opened meanwhile
  int (*flush)(void *u);         // what the app has in hand of the vault is on the card: 0; -1: it can't be written
  int (*step)(void *u, int (*f)(void *a, LvVault *v), void *a); // f, again and again until it says 1, a little at a time, where the open vault may be changed. 0: done; 1: it isn't open; -1: the app has stopped it
  // (these from within f)
  int (*room)(void *u, int n);   // the app has room for a vault of n items: 1
  void (*news)(void *u, int what, int i, const char *was); // it has changed:
  void (*brought)(void *u, const char *rel, const char *text); // this file of the vault's is another now, with that in it: LV_STORAGE or LV_SETTINGS (lv_vault_told), or LV_RESUME, that the app has in hand: it takes that in, and writes it ("t": 0, that one was let go of. One of its own that's later stays)
  // (this one from whatever thread)
  int (*in_use)(void *u, const char *path); // 1: that file's open (a video that's playing): it stays where it is
} LvHost;
// (items from i on are new; some have gone; i, which had the id `was`, has another number; a file of i's is here now, or
//  has another path, -1: of any; details or counts are others)
enum { LV_GREW = 1, LV_SHRANK, LV_NUMBERED, LV_CAME, LV_CHANGED };
#define LV_RESUME "_app/kv/resume.json" // (where videos were left)

typedef struct {
  char root[600];
  uint8_t key[32];
  int has_key, discreet;
  const LvHost *host; // (NULL: no app)
} LvCard;
int lv_card_ours(const LvCard *c, char *text[LV_LISTS]); // (each malloc'd, NULL: there's none. -1: one's there and can't be read, or the app's own can't be written)
int lv_card_raise(const LvCard *c, long next);           // (no new item gets a number below this any more)
// Where an item's own file really is: its path in the vault, NULL if it isn't here. uid: also in another folder, by its number
typedef const char *(*LvWhere)(void *u, const char *rel, const char *uid, long long *bytes);
int lv_card_take(const LvCard *c, char *const ours[LV_LISTS], const LvFolded *to, LvWhere where, void *u);
// These of ours get their new numbers, their files too: each one that's as it was. moved: a file has another path from here on
int lv_card_renumber(const LvCard *c, const LvRenum *r, int n, LvWhere where, void (*moved)(void *u, const char *from, const char *to), void *u);
// One that was cut short: undone, or finished. Before anything else is done with a vault, and with ours on the card (lv_card_ours) if it's open. 0, or -1: it can't be told
int lv_card_mend(const char *root, const uint8_t *key);
// These files are here now (paths in the vault), or their items' have new paths
int lv_card_came(const LvCard *c, char *const *rel, const long long *bytes, int n);
