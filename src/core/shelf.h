// The copies the Library keeps of its cards, and of the first moment of what moves on them, many to a file.
// (Each was a file of its own: opening one takes the Vita 5 to 20 ms, a folder on a memory card having no index, while a
//  card's picture is 20 to 40 KB, read in two. A screenful was opened one by one.) Here they lie one behind the other in
// batches of a few MB, those made together next to each other, and what's in them is known from one list, read as the vault
// is opened. So a screen's cards come in one or two reads, and those read stay in memory as long as there's room for them.
//   - a batch is written once, whole, and never changed: a new one takes in what's come since, and the last one if that was
//     small. The oldest goes when there's too much. Nothing's lost by it: these are copies, made again when they're wanted;
//   - for an Untraceable vault each file's encrypted with its key, the list too (lvcrypt.h);
//   - every copy has a check of its own: one that doesn't read as it was written isn't there.
// Any thread may ask, at once. What reads or writes the card says so: not for the drawing thread.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct LvShelf LvShelf;
typedef struct { uint64_t name; uint32_t kind; } LvShelfKey; // (whose, and which of its copies)

// The shelf in that folder (made if it isn't there; its parent is), at most so many bytes on the card, and so many of them in
// memory too. key: the vault's, or NULL; one there that isn't written that way goes. NULL: no memory. Reads the card
LvShelf *lv_shelf_open(const char *dir, const uint8_t *key, int64_t most, size_t room);
void lv_shelf_close(LvShelf *s); // (nobody uses it any more. What's not written yet isn't: lv_shelf_flush first)
enum { LV_SHELF_NO, LV_SHELF_CARD, LV_SHELF_HERE };
int lv_shelf_has(LvShelf *s, LvShelfKey k); // (it isn't there; on the card; in memory)
// Those of them that are on the card are brought into memory, in as few reads as it takes. Each can be had as soon as it's
// here, before the rest are. stop: looked at between two reads, or NULL. Reads the card
void lv_shelf_bring(LvShelf *s, const LvShelfKey *k, int n, const volatile int *stop);
// One of them, to look at until lv_shelf_done(hold): from memory, else read; one that's on its way is waited for. NULL: it isn't there. May read the card
const uint8_t *lv_shelf_get(LvShelf *s, LvShelfKey k, size_t *n, void **hold);
void lv_shelf_done(LvShelf *s, void *hold);
int lv_shelf_put(LvShelf *s, LvShelfKey k, const void *b, size_t n); // (copied; in place of the one there. 0; -1: no memory for it. On the card once it's flushed)
void lv_shelf_drop(LvShelf *s, LvShelfKey k);
size_t lv_shelf_waiting(LvShelf *s); // (how many bytes aren't on the card yet)
int lv_shelf_flush(LvShelf *s);      // (a batch of them is written: 1; there was nothing: 0; -1: it couldn't be, they're let go). Writes the card
void lv_shelf_empty(LvShelf *s);     // (all of it let go of, on the card too)
void lv_shelf_room(LvShelf *s, size_t room); // (so much in memory from now on; 0: nothing but what isn't on the card)
void lv_shelf_told(LvShelf *s, int *n, int64_t *card, size_t *memory, unsigned *reads); // (how many copies, their bytes on the card and in memory, how often the card was read)
