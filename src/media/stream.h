// The Browser's videos as they download, onto the card and played from there as they come (video.h,
// LvGrow). Four files in turn: the one shown, the one before, the next one's start, fetched ahead, and
// one being saved. One let go of part way keeps what came of it: shown again, it plays at once and the
// rest goes on.
#pragma once
#include "../core/net.h"
#include "video.h"

typedef struct {
  const char *key;  // which video: the same each time it's asked for (its page's address, or its file's)
  const char *page; // its page, said as where it's asked from (NULL: none)
  const char *file; // its file's address (find NULL)
  // ...or read from its page: 0 and the address in url, -1 and *err why not
  int (*find)(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err, void *u);
  void *u;
  int (*other)(const char *url, char *out, size_t cap); // another copy's address, when that one isn't there: 0 (NULL: none)
  const char *ext;
  int64_t upto;     // only its start, this many bytes (0: all of it)
} LvWant;

// Where its files go (a folder, no slash after it). What an earlier run left there is deleted.
void lv_stream_start(const char *dir);
extern long long (*lv_stream_room)(void);  // how much is free there, in bytes (-1 not known)
extern int (*lv_stream_memory)(size_t n);  // 1 when there's memory for n bytes more

// Downloads it, on this thread, going on from what's there. Two threads may each have one going; the same
// video asked for by both: the second waits, then goes on from where the first got to. 200: all of it is
// there, and it's this thread's until lv_stream_checked, called next, says if it's any good; 206: as far as
// asked; else what went wrong (*err), what came kept. *slot: its place, -1 when there was none.
int lv_stream_get(LvHttp *h, const LvWant *w, volatile int *cancel, volatile float *progress, int *slot, const char **err);
void lv_stream_checked(int slot, int ok); // (ok: its players may go on to its end; else it's forgotten)
void lv_stream_keep(int slot, int on);    // (being read: its place isn't given to another. Asked for before lv_stream_checked)
const char *lv_stream_path(int slot);
int64_t lv_stream_have(int slot);

// That video's download when any of it is here, its file into path: for lv_video_open_growing. NULL: none
// (path NULL: only looked at)
LvGrow *lv_stream_of(const char *key, char *path, size_t cap);
int lv_stream_busy(void); // one is downloading now
// Its files deleted, but for those a player is on or that are downloading: 1 when none is left.
int lv_stream_wipe(void);
