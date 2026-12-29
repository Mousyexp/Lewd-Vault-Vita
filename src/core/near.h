// From one Vita to another: the sender's side. The one that takes them has the transfer's server on (screens/wifi.c, /near/...
// and /upload), this one calls it: who's there, may I, which of these have you got, and then each file, in pieces, carried on
// from where it was when the connection breaks. It knows nothing of the vault or of how the two are connected (screens/near.c
// gives it a way to a connected socket: over the Wi-Fi they share, or straight from one to the other).
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
  int (*open)(void *u);   // a connected socket (blocking), or -1
  void *u;
  volatile int *stop;     // (set: whatever's going on ends within a moment)
  int patience;           // (seconds it goes on trying when the other can't be reached any more)
  char code[16];          // (what the other gave once it said yes)
  int s, kept;            // (its own: the socket, and whether it's still good for another question)
  volatile int64_t *sent; // (bytes on their way, as they go)
  volatile int *away;     // (1 as long as the other can't be reached)
} LvNear;

// What the other answers to "who's there": its number (as on its screen), whether it's taking files, and the room it has
typedef struct { int number, open; long long room; } LvNearWho;
int lv_near_who(LvNear *n, LvNearWho *w); // (1, or 0: nobody, or something else)

// May I? Waited for as long as the other's screen asks (`wait` seconds at most). 1: yes, and the code's kept; 0: no; -1: nobody
// answered, or it's gone
int lv_near_ask(LvNear *n, int number, int items, long long bytes, const char *token, int wait);

// Which of these it has already: lines of "when it was added TAB its name", have[k] is 1 or 0. 1, or 0: it couldn't be asked
int lv_near_have(LvNear *n, const char *lines, size_t len, char *have, int count);
int lv_near_plan(LvNear *n, int items, long long bytes); // (how much there really is to come)
int lv_near_end(LvNear *n, int sent, int failed);        // (that was all)

typedef struct {
  const char *file, *name, *category, *tags, *collection, *added, *source; // (as they are in the vault: UTF-8; file: what its file's called, for its kind)
  int nsfw, quality, width, height;
  double duration;
  long long size;
  const char *token; // (letters and digits: this file's, the same whenever it's tried again)
  long (*read)(void *u, uint64_t at, uint8_t *b, size_t n); // (its bytes; fewer than asked for: it can't be read)
  void *u;
  const uint8_t *thumb; size_t thumb_n; // (its small picture, or none)
} LvNearFile;
enum { LV_NEAR_SENT = 1, LV_NEAR_THERE = 2, LV_NEAR_REFUSED = 0, LV_NEAR_GONE = -1, LV_NEAR_FULL = -2, LV_NEAR_STOPPED = -3, LV_NEAR_UNREAD = -4 };
int lv_near_send(LvNear *n, const LvNearFile *f, char *why, size_t cap);
void lv_near_close(LvNear *n);

int lv_near_blocking(int s, int on);                                 // (0: calls on it come back at once)
int lv_near_ready(int s, int writing, int ms, volatile int *stop);   // (1: it can be read from, or written to)
int lv_near_connected(int s, int ms, volatile int *stop);            // (after connect() on one that comes back at once)
