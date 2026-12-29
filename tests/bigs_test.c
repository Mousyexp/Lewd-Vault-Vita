// The large textures kept from page to page (src/app/bigs.c): none is anyone's twice, none is lost, none is kept or made with
// memory short or a video open, and those that are short of memory get all of them back.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef struct { unsigned w, h; uint8_t *data; int whose; } vita2d_texture;
typedef int SceKernelMemBlockType;
enum { SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW };
#define RESERVE_CDRAM (8u << 20)
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))
static unsigned frame_no;
static int cdram = 100 << 20, live, is_lean, video, refuse, plain_way;
static unsigned vita2d_texture_get_width(const vita2d_texture *t) { return t->w; }
static unsigned vita2d_texture_get_height(const vita2d_texture *t) { return t->h; }
static void *vita2d_texture_get_datap(const vita2d_texture *t) { return t->data; }
static void tex_over(vita2d_texture *t, void *p, unsigned w, unsigned h) { t->data = p; t->w = w; t->h = h; }
static int bytes(unsigned w, unsigned h) { return (int)(w * h * 4); }
static vita2d_texture *tex_in(SceKernelMemBlockType type, unsigned w, unsigned h, int clear) {
  (void)type; (void)clear;
  if (__atomic_load_n(&cdram, __ATOMIC_ACQUIRE) < bytes(w, h) || __atomic_load_n(&refuse, __ATOMIC_ACQUIRE)) return NULL;
  vita2d_texture *t = calloc(1, sizeof *t);
  t->w = w; t->h = h; t->data = malloc(16);
  __atomic_sub_fetch(&cdram, bytes(w, h), __ATOMIC_ACQ_REL); __atomic_add_fetch(&live, 1, __ATOMIC_ACQ_REL);
  return t;
}
static void vita2d_free_texture(vita2d_texture *t) { __atomic_add_fetch(&cdram, bytes(t->w, t->h), __ATOMIC_ACQ_REL); __atomic_sub_fetch(&live, 1, __ATOMIC_ACQ_REL); free(t->data); free(t); }
static void tex_gone(vita2d_texture *t) { vita2d_free_texture(t); }
static int mem_free(int *user, int *c) { *user = 0; *c = __atomic_load_n(&cdram, __ATOMIC_ACQUIRE); return 0; }
static int lock_now(pthread_mutex_t *m) { return pthread_mutex_trylock(m) == 0; }
static int lean(void) { return is_lean; }
static int lv_video_any(void) { return __atomic_load_n(&video, __ATOMIC_ACQUIRE); }
static pthread_t made[4096]; static int nmade, busy;
static int aside_idle(void *(*what)(void *), void *arg) {
  if (busy || nmade == 4096) return 0;
  return pthread_create(&made[nmade], NULL, what, arg) == 0 ? ++nmade : 0;
}
#include "../src/app/bigs.c"
static int bad;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); bad = 1; } }
static void frames(int n) { for (int k = 0; k < n; k++) { frame_no++; bigs_look(); while (__atomic_load_n(&bigs.busy, __ATOMIC_ACQUIRE)) usleep(20); } }
static int kept(void) { int n = 0; for (int k = 0; k < BIGS; k++) for (int i = 0; i < BIG_MOST; i++) n += bigs.t[k][i] != NULL; return n; }

int main(void) {
  frames(30);
  check(kept() == 4 && live == 4, "two sheets and two banners are made");
  vita2d_texture *a = big_take(1024, 1024), *b = big_take(1024, 1024), *c = big_take(1024, 1024), *d = big_take(960, 400);
  check(a && b && a != b && !c && d && d->w == 960, "each is taken once");
  check(big_comes(BIG_SHEET) && !big_comes(BIG_BANNER), "one that's on its way is said to be, one that's there isn't");
  check(!big_take(512, 512) && !big_there(1024, 1024), "none of another size, none that isn't there");
  frames(30);
  check(kept() == 4 && live == 7, "those that were taken are made up for");
  check(!big_keep(a), "no more than so many are kept");
  vita2d_texture *e = big_take(1024, 1024);
  check(e && big_keep(a) && big_there(1024, 1024), "one let go of is there for the next");
  // memory short, a video open, the page to be lean: none made, none kept
  check(bigs_shed() == 4 && !kept(), "all given back when memory's short");
  frames(100); check(!kept() && !big_comes(BIG_SHEET), "and none made again at once, nor waited for");
  cdram = (int)(RESERVE_CDRAM + BIG_PLENTY) + 100; frames(400); check(!kept(), "none made that would leave less than plenty");
  cdram -= 200; frames(400); check(!kept() && !big_keep(b), "none kept either with less than that left");
  cdram = 100 << 20; video = 1; frames(400); check(!kept() && !big_keep(b) && !big_comes(BIG_SHEET), "nor while a video's open");
  video = 0; is_lean = 1; frames(400); check(!kept() && !big_keep(b), "nor when it's to be lean");
  is_lean = 0; busy = 1; frames(40); check(!kept() && !bigs.busy, "every helper busy: another time");
  busy = 0; refuse = 1; frames(40); check(!kept() && !bigs.busy, "no memory after all: it goes on");
  refuse = 0; frames(40); check(kept() == 4, "and they're there once it can be had");
  // (taken, let go of, shed and made at the same time, over and over: none is anyone's twice, and all of it comes back)
  vita2d_texture *have[6] = {b, e}; unsigned r = 5; int twice = 0;
  for (int go = 0; go < 60000; go++) {
    r = r * 1664525u + 1013904223u;
    const int k = (int)((r >> 20) % 6);
    if (go % 40 == 0) { frame_no += 11; bigs_look(); }
    if (go % 9001 == 0) { bigs_shed(); bigs.again = 0; }
    if (have[k]) { have[k]->whose = 0; if (!big_keep(have[k])) tex_gone(have[k]); have[k] = NULL; }
    else if ((have[k] = (r >> 12 & 1) ? big_take(1024, 1024) : big_take(960, 400))) { twice += have[k]->whose; have[k]->whose = 1; }
  }
  for (int k = 0; k < nmade; k++) pthread_join(made[k], NULL);
  check(!twice, "never anyone's twice");
  for (int k = 0; k < 6; k++) if (have[k]) tex_gone(have[k]);
  tex_gone(d);
  Gone *g = calloc(1, sizeof *g);
  while (g->n < 3 && (g->t[g->n] = tex_in(0, 64, 64, 0))) g->n++;
  gone_main(g);
  bigs_shed();
  check(live == 0, "and none is lost");
  if (!bad) printf("bigs: all passed (%d helpers' jobs)\n", nmade);
  return bad;
}
