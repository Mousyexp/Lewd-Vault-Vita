// What the Vita writes down when an app closes by itself (ux0:data/psp2core-*.psp2dmp: gzip, an ELF core within): which thread
// it was, why, and where in the code. Read at the next start, so that whoever uses the app can say what it was
#pragma once
#include <stddef.h>
// (path: the dump; module: the app's own name in it. out: one line. 1: it's this app's and could be read; 0: another's, or it couldn't)
int lv_dump_read(const char *path, const char *module, char *out, size_t cap);
