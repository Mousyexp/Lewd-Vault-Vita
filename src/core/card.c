// The memory card, gone easy on: card.h says how and why.
#include "card.h"
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define PIECE 32768 // (what the card gives a file at a time, at the least: a small one takes that much)
#define PATH 700

// (the next in an open folder, not itself nor the one it's in: 0 no more)
static int next_in(SceUID d, SceIoDirent *e) {
  do { memset(e, 0, sizeof *e); if (sceIoDread(d, e) <= 0) return 0; } while (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."));
  return 1;
}

// ---------- the copies kept ----------
uint64_t lv_keep_name(const char *a, const char *b, const char *c) {
  const char *of[3] = {a, b, c};
  uint64_t h = 1469598103934665603ull;
  for (int k = 0; k < 3; k++) {
    for (const char *s = of[k]; s && *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    h = (h ^ 0x100) * 1099511628211ull; // (where one ends and the next begins)
  }
  return h;
}
void lv_keep_path(const LvKeep *k, uint64_t name, const char *end, char *out, size_t cap) {
  snprintf(out, cap, "%s/%02x/%016llx%s", k->dir, (unsigned)(name % (unsigned)k->parts), (unsigned long long)name, end ? end : "");
}
void lv_keep_folder(const LvKeep *k, uint64_t name) {
  char p[PATH];
  snprintf(p, sizeof p, "%s/%02x", k->dir, (unsigned)(name % (unsigned)k->parts));
  if (sceIoMkdir(p, 0777) < 0) { sceIoMkdir(k->dir, 0777); sceIoMkdir(p, 0777); }
}

typedef struct { uint64_t when; uint32_t size; char name[44]; } Kept;
static int older(const void *a, const void *b) {
  uint64_t x = ((const Kept *)a)->when, y = ((const Kept *)b)->when;
  return x < y ? -1 : x > y;
}
static uint64_t made_at(const SceIoStat *s) {
  const SceDateTime *t = &s->st_mtime;
  return ((((uint64_t)t->year * 13 + t->month) * 32 + t->day) * 24 + t->hour) * 3600 + (uint64_t)t->minute * 60 + t->second;
}
int lv_keep_trim(const LvKeep *k, LvRest rest) {
  int64_t share = k->most / k->parts;
  int gone = 0, cap = 0;
  Kept *f = NULL;
  for (int part = 0; part < k->parts; part++) {
    char p[PATH + 48];
    snprintf(p, PATH, "%s/%02x", k->dir, (unsigned)part);
    rest(20);
    SceUID d = sceIoDopen(p);
    if (d < 0) continue;
    SceIoDirent e;
    int64_t all = 0;
    int n = 0;
    while (next_in(d, &e)) {
      if (SCE_S_ISDIR(e.d_stat.st_mode) || strlen(e.d_name) >= sizeof f->name) continue;
      if (n == cap) { Kept *g = realloc(f, (size_t)(cap + 256) * sizeof *g); if (!g) break; f = g; cap += 256; }
      f[n].when = made_at(&e.d_stat);
      f[n].size = (uint32_t)((e.d_stat.st_size + PIECE - 1) / PIECE * PIECE);
      strcpy(f[n].name, e.d_name);
      all += f[n++].size;
    }
    sceIoDclose(d);
    if (all <= share) continue;
    // (past its share: the oldest go, a quarter of it, so it isn't at its limit again the next day)
    qsort(f, (size_t)n, sizeof *f, older);
    for (int j = 0; j < n && all > share * 3 / 4; j++) {
      snprintf(p, sizeof p, "%s/%02x/%s", k->dir, (unsigned)part, f[j].name);
      rest(40);
      if (sceIoRemove(p) >= 0) { all -= f[j].size; gone++; }
    }
  }
  free(f);
  return gone;
}

// ---------- a folder emptied ----------
// (its names some at a time, then those removed, then read again: removing while reading can skip some)
int lv_card_empty(const char *dir, const char *but, LvRest rest) {
  enum { ROOM = 8192 };
  char *names = malloc(ROOM); // (each a letter, d for a folder, and its name)
  int left = 1;
  for (int more = names != NULL, done = 1; more && done;) {
    rest(20);
    SceUID d = sceIoDopen(dir);
    if (d < 0) { free(names); return 1; } // (there's no such folder)
    SceIoDirent e;
    size_t at = 0;
    more = done = left = 0;
    while (next_in(d, &e)) {
      size_t len = strlen(e.d_name) + 1;
      if (but && !strcmp(e.d_name, but)) { left = 1; continue; }
      if (at + 1 + len > ROOM) { more = 1; break; }
      names[at] = SCE_S_ISDIR(e.d_stat.st_mode) ? 'd' : 'f';
      memcpy(names + at + 1, e.d_name, len);
      at += 1 + len;
    }
    sceIoDclose(d);
    for (size_t k = 0; k < at; k += strlen(names + k) + 1) {
      char p[PATH + 256];
      snprintf(p, sizeof p, "%s/%s", dir, names + k + 1);
      rest(40);
      if (names[k] == 'd' ? lv_card_empty(p, but, rest) : sceIoRemove(p) >= 0) done = 1;
      else left = 1;
    }
  }
  free(names);
  return !left && sceIoRmdir(dir) >= 0;
}

// ---------- sizes ----------
static int64_t bytes_in(const char *dir, LvRest rest, int depth) {
  rest(10);
  SceUID d = sceIoDopen(dir);
  if (d < 0) return 0;
  SceIoDirent e;
  int64_t all = 0;
  while (next_in(d, &e)) {
    if (!SCE_S_ISDIR(e.d_stat.st_mode)) { all += e.d_stat.st_size; continue; }
    char p[PATH + 256];
    snprintf(p, sizeof p, "%s/%s", dir, e.d_name);
    if (depth < 6) all += bytes_in(p, rest, depth + 1);
  }
  sceIoDclose(d);
  return all;
}
int64_t lv_card_bytes(const char *dir, LvRest rest) { return bytes_in(dir, rest, 0); }

// (the card takes capitals and small letters for the same)
static uint32_t hash_more(uint32_t h, const char *s, size_t n) {
  for (; n--; s++) h = (h ^ (uint32_t)(*s >= 'A' && *s <= 'Z' ? *s + 32 : (unsigned char)*s)) * 16777619u;
  return h;
}
void lv_card_sizes(char *const *paths, int n, int64_t *bytes, LvRest rest) {
  uint32_t slots = 64;
  while (slots < (uint32_t)n * 2) slots *= 2;
  int *first = malloc(slots * sizeof *first), *next = malloc(((size_t)n + 1) * sizeof *next); // (the files, found by their paths)
  int ok = first && next;
  if (ok) memset(first, -1, slots * sizeof *first);
  for (int i = 0; i < n; i++) {
    bytes[i] = 0;
    if (!ok || !paths[i] || !strrchr(paths[i], '/')) continue;
    uint32_t h = hash_more(2166136261u, paths[i], strlen(paths[i])) & (slots - 1);
    next[i] = first[h]; first[h] = i;
    bytes[i] = -1; // (not known yet)
  }
  for (int i = 0; i < n; i++) {
    if (bytes[i] >= 0) continue;
    // (its folder's list, for all the files wanted from it)
    size_t len = (size_t)(strrchr(paths[i], '/') - paths[i]) + 1;
    uint32_t from = hash_more(2166136261u, paths[i], len);
    char dir[PATH];
    snprintf(dir, sizeof dir, "%.*s", (int)len - 1, paths[i]);
    rest(20);
    SceUID d = sceIoDopen(dir);
    SceIoDirent e;
    while (d >= 0 && next_in(d, &e)) {
      if (SCE_S_ISDIR(e.d_stat.st_mode)) continue;
      for (int j = first[hash_more(from, e.d_name, strlen(e.d_name)) & (slots - 1)]; j >= 0; j = next[j])
        if (bytes[j] < 0 && !strncasecmp(paths[j], paths[i], len) && !strcasecmp(paths[j] + len, e.d_name)) bytes[j] = e.d_stat.st_size;
    }
    if (d >= 0) sceIoDclose(d);
    for (int j = i; j < n; j++) if (bytes[j] < 0 && !strncasecmp(paths[j], paths[i], len) && !strchr(paths[j] + len, '/')) bytes[j] = 0; // (not there)
  }
  free(first); free(next);
}
