#pragma once
// Where the app's threads run, and which goes first (threads.c); and what one tells another without a lock.
#define LV_PRIO 0x10000100 // (the drawing thread's: the system's usual. Less goes first)

// 1: the threads the calling thread makes from here on decode pictures (FFmpeg makes its own); 2: they do, but
// after everything else there is; 0: no longer
void lv_threads_decode(int on);
// The drawing thread, each frame: it begins, and it has only the screen's next beat to wait for. While that takes longer
// than it should, the jobs go first (threads.c)
void lv_draw_begins(void);
void lv_draw_ends(void);

// A number or a pointer one thread sets and another looks at without a lock, and what it stands for: whatever was
// written before flag_set is there for whoever sees it with flag_get. (A volatile promises only that it's looked at
// each time: the Vita's processor may show it before what it announces, a crash once in a very long while.) Volatile
// alone is for a mere look: a count, or something then read again under its lock.
#define flag_set(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define flag_get(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
