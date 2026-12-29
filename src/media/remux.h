// A streamed video that came in pieces (hls.h) as a proper MP4, for the vault: the same pictures and sound, nothing encoded
// again, without the pieces' packets round them. It's written nowhere: read from its start on, it's made as it's read, so an
// encrypted vault's file is never on the card in the clear. (It's gone through twice: once to know how long it will be and
// what its index says, once for its bytes.)
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct LvRemux LvRemux;
typedef int64_t (*LvRemuxRead)(void *u, int64_t at, uint8_t *b, int n); // (up to n bytes of the video as it came: how many, 0 its end, below 0 it failed)
// size: how long that is. *stop (or NULL): 1 and it gives up. NULL: *why
LvRemux *lv_remux_open(LvRemuxRead read, void *u, int64_t size, volatile int *stop, const char **why);
int64_t lv_remux_size(const LvRemux *r);
// Up to n of the MP4's bytes from `at` on: how many, 0 its end, below 0 it failed. Its beginning and its index are at hand; what's
// between them is made in order, so going back in there means beginning again
int lv_remux_read(LvRemux *r, int64_t at, uint8_t *b, int n);
void lv_remux_close(LvRemux *r);
