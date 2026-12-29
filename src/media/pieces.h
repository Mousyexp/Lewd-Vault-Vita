// One piece of memory, taken once and cut up into runs of pages: for pictures too small to go to the system for each. That,
// and telling the GPU of it, takes milliseconds, of a frame that has sixteen. No more here than which pages are whose.
// (header only: src/app/base.c has two of them; tests/pieces_test.c)
#pragma once
#include <stddef.h>
#include <string.h>

#define PIECE_PAGE 4096u
#define PIECES_MOST 1536
#define PIECE_RUN 254 // (the longest run, in pages)
typedef struct { int pages, held; unsigned char len[PIECES_MOST]; } Pieces; // (len: how long the run is that begins there; 0: free. Within a run it isn't looked at)

static inline int pieces_of(size_t bytes) { return (int)((bytes + PIECE_PAGE - 1) / PIECE_PAGE); }
static inline void pieces_start(Pieces *p, size_t bytes) {
  memset(p, 0, sizeof *p);
  p->pages = (int)(bytes / PIECE_PAGE);
  if (p->pages > PIECES_MOST) p->pages = PIECES_MOST;
}
// Room for that much: the page it begins at, or -1. The smallest gap that will do (the first, among those), so that large ones stay whole
static inline int pieces_take(Pieces *p, size_t bytes) {
  const int need = pieces_of(bytes);
  int best = -1, room = PIECES_MOST + 1;
  if (need < 1 || need > PIECE_RUN || need > p->pages - p->held) return -1;
  for (int k = 0; k < p->pages; ) {
    if (p->len[k]) { k += p->len[k]; continue; }
    const int from = k;
    while (k < p->pages && !p->len[k]) k++;
    if (k - from >= need && k - from < room) { best = from; room = k - from; if (room == need) break; }
  }
  if (best < 0) return -1;
  memset(p->len + best, 0, (size_t)need); // (only its first page says how long it is)
  p->len[best] = (unsigned char)need;
  p->held += need;
  return best;
}
static inline void pieces_let(Pieces *p, int at) {
  if (at < 0 || at >= p->pages || !p->len[at]) return;
  p->held -= p->len[at];
  p->len[at] = 0;
}
