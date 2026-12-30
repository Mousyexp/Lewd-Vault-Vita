// See trail.h. A file of lines, all as long, one for each thread, written over in its place: what's handed to the system is on the
// card whatever becomes of the app a moment later.
#include "trail.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#ifdef __vita__
#include <psp2/io/fcntl.h>
static int file_open(const char *p, int anew) { return sceIoOpen(p, anew ? SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC : SCE_O_WRONLY, 0666); }
static int file_put(int f, const void *b, unsigned n, unsigned at) { return sceIoPwrite(f, b, n, at); }
static void file_close(int f) { sceIoClose(f); }
#else
static int file_open(const char *p, int anew) { return open(p, anew ? O_WRONLY | O_CREAT | O_TRUNC : O_WRONLY, 0666); }
static int file_put(int f, const void *b, unsigned n, unsigned at) { return (int)pwrite(f, b, n, at); }
static void file_close(int f) { close(f); }
#endif
enum { OWN = 2, LINES = OWN + LV_TRAIL_THREADS };
volatile int lv_trail_is;
const char *volatile lv_trail_step;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; // (the file, and whose line is which)
static int file = -1, nwho;
static pthread_t who[LV_TRAIL_THREADS];

static void put(int line, const char *text) { // (mx held)
  char l[LV_TRAIL_LINE];
  if (file < 0) return;
  size_t n = 0;
  for (; n < sizeof l - 1 && text[n]; n++) l[n] = (unsigned char)text[n] < 32 ? ' ' : text[n];
  memset(l + n, ' ', sizeof l - 1 - n);
  l[sizeof l - 1] = '\n';
  file_put(file, l, sizeof l, (unsigned)line * sizeof l);
}
int lv_trail_begin(const char *path) {
  pthread_mutex_lock(&mx);
  if (file < 0) {
    file = file_open(path, 1); nwho = 0;
    for (int k = 0; k < LINES; k++) put(k, "");
    if (file >= 0) { file_close(file); file = file_open(path, 0); } // (closed once: its size is on the card too)
  }
  const int is = file >= 0;
  pthread_mutex_unlock(&mx);
  lv_trail_is = is;
  return is;
}
void lv_trail_end(void) {
  lv_trail_is = 0;
  pthread_mutex_lock(&mx);
  if (file >= 0) file_close(file);
  file = -1;
  pthread_mutex_unlock(&mx);
}
void lv_trail_at(int line, const char *text) {
  if (!lv_trail_is || line < 0 || line >= OWN) return;
  pthread_mutex_lock(&mx);
  put(line, text);
  pthread_mutex_unlock(&mx);
}
void lv_trail(const char *what, const char *of) {
  if (!lv_trail_is) return;
  char l[LV_TRAIL_LINE];
  if (of) { const char *h = strstr(of, "://"); if (h) of = h + 3; }
  if (of && !strncmp(of, "www.", 4)) of += 4;
  snprintf(l, sizeof l, "%s%s%.*s", what ? what : "", of ? " " : "", of ? (int)strcspn(of, "/?#") : 0, of ? of : "");
  const pthread_t me = pthread_self();
  pthread_mutex_lock(&mx);
  int k = 0;
  while (k < nwho && !pthread_equal(who[k], me)) k++;
  if (k == nwho && nwho < LV_TRAIL_THREADS) who[nwho++] = me;
  if (k < nwho) put(OWN + k, l);
  pthread_mutex_unlock(&mx);
}
int lv_trail_read(const char *path, char out[][LV_TRAIL_LINE], int most) {
  FILE *f = fopen(path, "rb");
  char l[LV_TRAIL_LINE];
  int n = 0, last = 0;
  if (!f) return 0;
  for (int k = 0; k < LINES && n < most && fread(l, 1, sizeof l, f) == sizeof l; k++) {
    size_t e = sizeof l - 1;
    if (l[e] != '\n') break; // (not one of these)
    while (e && l[e - 1] == ' ') e--;
    l[e] = 0;
    for (char *c = l; *c; c++) if ((unsigned char)*c < 32) *c = ' ';
    if (!e && k >= OWN) continue; // (that thread was at nothing)
    memcpy(out[n++], l, sizeof l);
    if (e) last = 1;
  }
  fclose(f);
  return last ? n : 0;
}
