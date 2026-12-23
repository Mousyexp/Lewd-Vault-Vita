#pragma once
// Where the app's threads run, and which goes first (threads.c).
#define LV_PRIO 0x10000100 // (the drawing thread's: the system's usual. Less goes first)

// 1: the threads the calling thread makes from here on decode pictures (FFmpeg makes its own); 0: no longer
void lv_threads_decode(int on);
