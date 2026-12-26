// The memory card, gone easy on. It does one thing at a time, and a folder on it has no index: opening
// a file, asking its size or removing it reads the folder through as far as that file, longer the more
// there are. So what the app does there of its own accord, with nobody waiting for it:
//   - the copies it keeps (the Library's cards, the Browser's previews) are shared out among many small
//     folders (LvKeep), and each folder's oldest go when it's past its share;
//   - files' sizes come with their folder's list, read once, never asked for one by one;
//   - all of it is done a piece at a time, with a rest before each, as long as a video is open (LvRest).
// (Before, a cache that had grown past its limit lost thousands of files in one go some seconds after
//  each start, and opening Settings asked for every file's size: the card was kept busy with that,
//  whatever was playing.)
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef void (*LvRest)(int ms); // (waits: ms at least)

// The copies kept: up to `most` bytes (as the card counts them) in `parts` folders in `dir`, whose own
// folder is there already
typedef struct LvKeep { const char *dir; int parts; int64_t most; } LvKeep;
// (one name for the three; NULL: nothing)
static inline uint64_t lv_keep_name(const char *a, const char *b, const char *c) {
  const char *of[3] = {a, b, c};
  uint64_t h = 1469598103934665603ull;
  for (int k = 0; k < 3; k++) {
    for (const char *s = of[k]; s && *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    h = (h ^ 0x100) * 1099511628211ull; // (where one ends and the next begins)
  }
  return h;
}
void lv_keep_path(const LvKeep *k, uint64_t name, const char *end, char *out, size_t cap);
void lv_keep_folder(const LvKeep *k, uint64_t name); // (made, for a file going there)
int lv_keep_trim(const LvKeep *k, LvRest rest);      // (how many files went)

// Everything in a folder gone, and it too, but files called `but` (NULL: none). 1: nothing's left
int lv_card_empty(const char *dir, const char *but, LvRest rest);
// The size of all the files under a folder
int64_t lv_card_bytes(const char *dir, LvRest rest);
// Each file's size, 0 where it isn't there
void lv_card_sizes(char *const *paths, int n, int64_t *bytes, LvRest rest);
