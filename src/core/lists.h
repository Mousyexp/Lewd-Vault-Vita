// The five lists of a vault (fold.h) kept the same on this card and in Drive, wherever a sync breaks off: Drive's are
// taken into ours, then ours go up. Before each of those steps it's noted on the card what the next sync has to know:
// which of Drive's versions ours holds already, the one that's being taken in, the one on its way up; and each
// version's words are kept, by its md5, for as long as it's what both sides go by. So who changed what since is always
// known, a list that hasn't changed isn't fetched again, and nothing is counted twice.
// A sync does it twice: first Drive's are only taken in (and Drive's next number raised over what's new here: those
// numbers are ours then); then the files go both ways; then ours go up. No list there ever names a file that isn't there.
// What touches the card, Drive or the open vault is the caller's to do (LvListsDo): src/core/drive.c does it for
// real, tests/fold_test.c with made-up devices, cut short at any of these.
#pragma once
#include "fold.h"

typedef struct {
  void *u;
  int (*file)(void *u, const char *rel, const char *uid); // (fold.h; synced, discreet and top too)
  int synced, discreet;
  long top;
  // (each of these: 0, or -1 and that's the end of it, for this time)
  int (*raise)(void *u, long next);                                      // no new item here gets a number below this one any more
  int (*ours)(void *u, char *text[LV_LISTS]);                            // ours as they are, with all that the app has in hand (malloc'd; NULL: there's none)
  int (*renumber)(void *u, const LvRenum *r, int n);                     // these of ours get other numbers: their files, the lists, the open vault. (Any that isn't as it was any more is left: it's looked at again)
  int (*take)(void *u, char *const ours[LV_LISTS], const LvFolded *to);  // what's new for us (to->here), into the lists and the open vault
  int (*ready)(void *u, const char *index);                              // every file this index.csv names that's here is to be in Drive now: its rows go up next
  int (*theirs)(void *u, char md5[LV_LISTS][33]);                        // which versions Drive has this moment ("": none)
  void (*whose)(void *u, char id[LV_LISTS][80]);                         // and of which files of Drive's those are (may be NULL: always of the same ones)
  int (*fetch)(void *u, int k, const char *md5, char **text);            // one of them, as text (1: it's another by now)
  int (*pack)(void *u, int k, const char *text, char md5[33]);           // a new one made ready to go up
  int (*send)(void *u, int k, const char *md5);                          // and up it goes
  char *(*note)(void *u);                                                // the note, malloc'd (NULL: there's none)
  int (*note_is)(void *u, const char *text);
  char *(*kept)(void *u, int k, const char *md5);                        // a version's words, malloc'd (NULL: not kept)
  int (*keep)(void *u, int k, const char *md5, const char *text);
  void (*sweep)(void *u, int k, const char *md5);                        // (every other version of that list isn't needed any more)
  int (*may)(void *u, int gone, int of, int t_gone, int t_of);           // (NULL: it may.) So many items of all that are here, and of Drive's, are about to go. 0; -1: not that. Nothing's been changed yet
} LvListsDo;
typedef struct {
  char *index, *gone;                // (index.csv and the log of deletions as they are now, malloc'd; NULL: there's none)
  int added, removed, changed, counts;  // (what came of it here)
  int t_added, t_removed, t_changed, sent; // (and in Drive; sent: how many lists went up)
  int rounds;                        // (over 1: another device was at it at the same time, and what's known of Drive's files is old)
} LvListsDid;
enum { LISTS_STOPPED = -1, LISTS_ODD_THERE = -2, LISTS_ODD_HERE = -3, LISTS_BUSY = -4, LISTS_NO = -5 }; // (one of Drive's, of ours isn't a vault's list; Drive's changed again and again meanwhile; may said no)
int lv_lists_sync(const LvListsDo *d, int send, LvListsDid *did); // (0, or one of those. send 0: Drive's are only taken in. did's to be freed: lv_lists_over)
void lv_lists_over(LvListsDid *did);
int lv_lists_had(const char *note); // (this note tells of an index.csv that both had)
int lv_lists_news(const char *note, char *const ours[LV_LISTS]); // (a bit for each of ours that says something, by this note, that Drive wasn't told of, or isn't known to have been)

// ---- the vault's other files ----
// What the lists say of one: WANTED: they name it, or it's an item's whose own isn't on either side. OF_ITEM: by its name
// it's an item's (000123_..., _app/thumbs/000123.jpg). OVER: it's done with: its item was deleted, or has its file under another name
enum { FILE_WANTED = 1, FILE_OF_ITEM = 2, FILE_OVER = 4 };
typedef struct LvSaid LvSaid;
LvSaid *lv_said(const char *index, const char *gone, int discreet, int (*there_is)(void *u, const char *rel), void *u); // (there_is: 1 it's there on either side, 2 not at that place, but one with its name in another folder. NULL: no memory for it)
int lv_said_of(const LvSaid *s, const char *rel);
long lv_file_number(const char *rel, int *helper); // (the number of the item that it's a file of, by its name. 0: of none. helper: its thumbnail, its clip…, not its own)
void lv_said_free(LvSaid *s);
// What's to be done with it. here, there: it's on this card, in Drive; step: both had it after the last sync, new_here,
// new_there: and it has been changed on that side since; said: the above.
// GONE_THERE: deleted there, so it goes here; GONE_HERE: the other way round, once the lists are there; AWAY: on both
// sides; TWO: one on each side, maybe the same; LEFT: nothing's done about it
enum { FILE_FINE, FILE_UP, FILE_DOWN, FILE_GONE_THERE, FILE_GONE_HERE, FILE_AWAY, FILE_TWO, FILE_LEFT };
int lv_file_act(int here, int there, int step, int new_here, int new_there, int said);
