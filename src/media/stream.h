// The Browser's videos as they download, onto the card and played from there as they come (video.h,
// LvGrow). Four files in turn: the one shown, the two before and one being saved. One let go of part way
// keeps what came of it: shown again, it plays at once and the rest goes on. Fourteen more are for those
// only a few pictures are wanted of, the cards' moving previews: they never push out one that was played.
//
// A video comes in the order its player wants it in: from its start on, or from wherever it's gone to, and
// then what was left out, so that all of it is here in the end. Its bytes go onto the card in the order they
// come, one after the other: only read its file through lv_stream_read (or LvGrow's read), which knows where
// each of them is.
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
  int64_t little;   // (or 0: all of it) only some pictures of it: so many bytes of it at most, a little ahead of who
                    // reads it (lv_stream_few), a megabyte at a time. 206: that much is here, or it's been enough. It goes on
                    // until then, or until it's cancelled. Its place is kept (lv_stream_keep) whatever came of it
  volatile int *taken;  // (or NULL) of those: 1 once it has its place, and what's here of it may be read
  volatile int *enough; // (or NULL) 1 once no more of it is wanted, after whoever is reading it now. What's all but here
                        // still comes: its connection stays open for the next one
} LvWant;

// Where its files go (a folder, no slash after it). What an earlier run left there is deleted.
void lv_stream_start(const char *dir);
extern long long (*lv_stream_room)(void);  // how much is free there, in bytes (-1 not known)
extern int (*lv_stream_memory)(size_t n);  // 1 when there's memory for n bytes more

// Downloads it, on this thread, going on from what's there. Two threads may each have one going; the same
// video asked for by both: the second waits, then goes on from where the first got to. 200: all of it is
// there, and it's this thread's until lv_stream_checked, called next, says if it's any good; else what
// went wrong (*err), what came kept. *slot: its place, -1 when there was none.
int lv_stream_get(LvHttp *h, const LvWant *w, volatile int *cancel, volatile float *progress, int *slot, const char **err);
void lv_stream_checked(int slot, int ok); // (ok: its players may go on to its end; else it's forgotten)
void lv_stream_keep(int slot, int on);    // (being read: its place isn't given to another. Asked for before lv_stream_checked)
const char *lv_stream_path(int slot);     // (its file, to open: lv_stream_read's fd)
int64_t lv_stream_have(int slot);         // (how much of it is here from its start on, without a gap)
int64_t lv_stream_size(int slot);         // (how long all of it is, 0: not known)
int lv_stream_pieces(int slot);           // (1: it came in pieces, hls.h: what's read of it is MPEG-TS, a good part of it empty packets. Kept, it's made an MP4: remux.h)
int64_t lv_stream_packed(int slot);       // (of such a one, all of it here: how much it is without those)
int lv_stream_read_packed(int slot, int fd, int64_t at, void *b, int n); // (and that, as lv_stream_read)
int lv_stream_read(int slot, int fd, int64_t at, void *b, int n); // (up to n of its bytes from at on: how many, 0 none, below 0 the card failed)

// That video's download when any of it is here, its file into path: for lv_video_open_growing. NULL: none
// (path NULL: only looked at)
LvGrow *lv_stream_of(const char *key, char *path, size_t cap);
LvGrow *lv_stream_look(const char *key, char *path, size_t cap); // (the same for the drawing thread: NULL too when it would have to wait)
LvGrow *lv_stream_few(const char *key, char *path, size_t cap);  // (the same for one there's only a little of, and only for those pictures)
void lv_stream_rest(int on); // (what's fetched for those waits: something else is wanted first)
int lv_stream_passing(int slot); // (what went wrong with it may be over in a while: not that there's no room for it)
int lv_stream_busy(void); // one is downloading now
// Its files deleted, but for those a player is on or that are downloading: 1 when none is left.
int lv_stream_wipe(void);
