// What each thread was at, as it's left on the card (src/core/trail.c): several threads at once, a thread that's done, words too long
// for a line, more threads than lines, and files that aren't one of these
#include "../src/core/trail.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
static pthread_barrier_t bar;
static void *thread(void *arg) {
  const int k = (int)(long)arg; char u[80];
  snprintf(u, sizeof u, "https://www.site%d.example/a/page?key=secret", k);
  for (int i = 0; i < 400; i++) { lv_trail("asks", u); lv_trail("reads the answer of", u); }
  if (k == 1) lv_trail(NULL, NULL);
  pthread_barrier_wait(&bar);
  return NULL;
}
int main(void) {
  char p[] = "/tmp/lv_trailXXXXXX", l[20][LV_TRAIL_LINE];
  close(mkstemp(p));
  lv_trail("asks", "https://before.example/"); // (nothing's written yet)
  CHECK(!lv_trail_read(p, l, 20), "an empty one says something");
  CHECK(lv_trail_begin(p) && lv_trail_is, "it isn't written");
  CHECK(!lv_trail_read(p, l, 20), "nothing's been said yet");
  enum { MANY = LV_TRAIL_THREADS + 3 };
  pthread_t t[MANY];
  pthread_barrier_init(&bar, NULL, MANY + 1);
  lv_trail_at(0, "the page: cards, 12 frames in"); lv_trail_at(1, "12 MB left"); lv_trail_at(5, "not a line of its own");
  for (int k = 0; k < MANY; k++) pthread_create(&t[k], NULL, thread, (void *)(long)k);
  pthread_barrier_wait(&bar);
  // (read as it is when the app's gone: nothing's been closed)
  const int n = lv_trail_read(p, l, 20);
  CHECK(n >= 2 + LV_TRAIL_THREADS - 1 && n <= 2 + LV_TRAIL_THREADS, "%d lines", n);
  CHECK(!strcmp(l[0], "the page: cards, 12 frames in") && !strcmp(l[1], "12 MB left"), "\"%s\", \"%s\"", l[0], l[1]);
  for (int k = 2; k < n; k++) CHECK(!strncmp(l[k], "reads the answer of site", 24) && !strcmp(l[k] + strcspn(l[k], "."), ".example"), "\"%s\"", l[k]);
  for (int k = 0; k < MANY; k++) pthread_join(t[k], NULL);
  char lng[300]; memset(lng, 'x', sizeof lng); lng[299] = 0; lng[20] = '\n';
  lv_trail_at(0, lng);
  CHECK(lv_trail_read(p, l, 20) == n && strlen(l[0]) == LV_TRAIL_LINE - 1 && l[0][20] == ' ', "a long one: \"%s\"", l[0]);
  CHECK(lv_trail_read(p, l, 1) == 1, "no more than there's room for");
  lv_trail_end();
  lv_trail_at(0, "after"); lv_trail("after", NULL);
  CHECK(lv_trail_read(p, l, 20) == n && l[0][0] == 'x', "written on");
  FILE *f = fopen(p, "wb"); for (int k = 0; k < 4000; k++) fputc(k * 7919 >> 3 & 255, f); fclose(f);
  CHECK(!lv_trail_read(p, l, 20), "something else is read as one");
  CHECK(lv_trail_begin(p) && !lv_trail_read(p, l, 20), "begun again it's empty");
  lv_trail_end();
  unlink(p);
  CHECK(!lv_trail_read(p, l, 20), "one that isn't there"); CHECK(!lv_trail_begin("/no/such/place") && !lv_trail_is, "a place there isn't");
  if (!bad) printf("trail: all passed\n");
  return bad;
}
