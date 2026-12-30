// The last thing each thread was at, on the card as it goes: read when the app starts again, if it had closed by itself. The Vita's
// own report of that says where in the code it was (dump.h); this says what with: which site's answer, whose picture, how much memory
// was left. Only while something's being watched over (screens/comics.c: a session's first opening of Comics), and never on the
// drawing thread: it leaves word of where it is in lv_trail_step, and a helper writes that down.
#pragma once
enum { LV_TRAIL_THREADS = 14, LV_TRAIL_LINE = 96 };
extern volatile int lv_trail_is;                // (1: it's being written)
extern const char *volatile lv_trail_step;      // (the drawing thread's: words that stay where they are)
int lv_trail_begin(const char *path);           // 1: from now on. On a worker
void lv_trail_end(void);                        // no more of it; what's there stays
void lv_trail(const char *what, const char *of); // (this thread: "asks", an address, of which only the site is told; or any other word, or NULL)
void lv_trail_at(int line, const char *text);   // (0 and 1: the helper's own, the drawing thread's place and the memory)
int lv_trail_read(const char *path, char out[][LV_TRAIL_LINE], int most); // how many lines there are: 0 and 1 as above, then the threads', what each was in the middle of
