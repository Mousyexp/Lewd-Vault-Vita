// What the app does on the memory card of its own accord (src/core/card.c), on a made-up card that keeps
// count: the oldest copies go and no more than need to, a folder is emptied but for what stays, sizes come
// from one reading of each folder however many files are asked for, and there's a rest before every piece
// of it (a video being played has the card to itself then).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "../src/core/card.h"
#include "player/vita.h"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)

// ---- the card (capitals and small letters are the same to it) ----
typedef struct { char in[64], name[48]; int dir, when, held; int64_t size; } Node; // (held: in use, it can't be removed)
static Node *node;
static int nnode, cap;
static long listed, removed, unrested; // (names read; files gone; pieces of work with no rest before them)
static int lists, rested, slept;
static void rest(int ms) { rested = 1; slept += ms; }
static void piece(void) { if (!rested) unrested++; rested = 0; }
static Node *find(const char *path) {
  const char *s = strrchr(path, '/');
  size_t n = s ? (size_t)(s - path) : 0;
  for (int k = 0; k < nnode; k++) if (node[k].name[0] && !strcasecmp(node[k].name, s ? s + 1 : path) && strlen(node[k].in) == n && !strncasecmp(node[k].in, path, n)) return &node[k];
  return NULL;
}
static Node *put(const char *in, const char *name, int dir, int64_t size, int when) {
  if (nnode == cap) node = realloc(node, (size_t)(cap = cap ? cap * 2 : 1024) * sizeof *node);
  Node *f = &node[nnode++];
  memset(f, 0, sizeof *f);
  snprintf(f->in, sizeof f->in, "%s", in); snprintf(f->name, sizeof f->name, "%s", name);
  f->dir = dir; f->size = size; f->when = when;
  return f;
}
static int64_t held_by(const char *in, int *files) {
  int64_t all = 0;
  if (files) *files = 0;
  for (int k = 0; k < nnode; k++) if (node[k].name[0] && !node[k].dir && !strcmp(node[k].in, in)) { all += (node[k].size + 32767) / 32768 * 32768; if (files) ++*files; }
  return all;
}
static void wipe(void) { nnode = 0; listed = removed = unrested = 0; lists = rested = slept = 0; }
typedef struct { char dir[128]; int at, open; } Open;
static Open open_[16];
SceUID sceIoDopen(const char *path) {
  piece();
  Node *f = find(path);
  if (!f || !f->dir) return -1;
  for (int k = 0; k < 16; k++) if (!open_[k].open) { open_[k] = (Open){.at = -2, .open = 1}; snprintf(open_[k].dir, sizeof open_[k].dir, "%s", path); lists++; return k; }
  return -1;
}
int sceIoDread(SceUID d, SceIoDirent *e) {
  Open *o = &open_[d];
  memset(e, 0, sizeof *e);
  e->d_stat.st_mode = 0010000;
  if (o->at < 0) { strcpy(e->d_name, o->at++ == -2 ? "." : ".."); return 1; } // (itself, and the one it's in, first)
  while (o->at < nnode && (!node[o->at].name[0] || strcasecmp(node[o->at].in, o->dir))) o->at++;
  if (o->at >= nnode) return 0;
  const Node *f = &node[o->at++];
  strcpy(e->d_name, f->name);
  e->d_stat.st_mode = f->dir ? 0010000 : 0020000;
  e->d_stat.st_size = f->size;
  e->d_stat.st_mtime = (SceDateTime){.year = (unsigned short)(2020 + f->when / 1000000), .month = (unsigned short)(1 + f->when / 100000 % 10), .day = (unsigned short)(1 + f->when / 10000 % 10), .hour = (unsigned short)(f->when / 1000 % 10), .minute = (unsigned short)(f->when / 100 % 10), .second = (unsigned short)(f->when % 100 % 60)};
  listed++;
  return 1;
}
int sceIoDclose(SceUID d) { open_[d].open = 0; return 0; }
int sceIoRemove(const char *path) { piece(); Node *f = find(path); if (!f || f->dir || f->held) return -1; f->name[0] = 0; removed++; return 0; }
int sceIoRmdir(const char *path) {
  Node *f = find(path);
  if (!f || !f->dir) return -1;
  for (int k = 0; k < nnode; k++) if (node[k].name[0] && !strcmp(node[k].in, path)) return -1;
  f->name[0] = 0;
  return 0;
}
int sceIoMkdir(const char *path, int mode) {
  char in[128];
  snprintf(in, sizeof in, "%s", path);
  char *s = strrchr(in, '/');
  if (find(path)) return -1;
  if (s) *s = 0;
  if (s && s != in && !find(in)) return -1; // (the folder it goes in isn't there)
  put(s ? in : "", s ? s + 1 : path, 1, 0, 0);
  return 0;
}

static const LvKeep K = {"ux0:/cards", 8, 8 * 4 * 32768}; // (four small files a folder)
static void names(void) {
  CHECK(lv_keep_name("ab", "c", "d") != lv_keep_name("a", "bc", "d") && lv_keep_name("ab", "", NULL) != lv_keep_name("a", "b", NULL), "two different three-part names came out the same");
  CHECK(lv_keep_name("a", NULL, NULL) == lv_keep_name("a", "", ""), "nothing and an empty name differ");
  int in[8] = {0};
  for (int k = 0; k < 4000; k++) {
    char id[24], p[80];
    snprintf(id, sizeof id, "item-%d", k);
    uint64_t n = lv_keep_name("ux0:vault", id, NULL);
    lv_keep_path(&K, n, "-h224.jpg", p, sizeof p);
    int part = -1; unsigned long long h = 0; char end[16] = "";
    CHECK(sscanf(p, "ux0:/cards/%2x/%16llx%15s", (unsigned *)&part, &h, end) == 3 && h == n && !strcmp(end, "-h224.jpg") && part >= 0 && part < 8, "a copy's path: %s", p);
    if (part >= 0 && part < 8) in[part]++;
  }
  for (int k = 0; k < 8; k++) CHECK(in[k] > 400 && in[k] < 600, "folder %d has %d of 4000 copies: not shared out evenly", k, in[k]);
  wipe();
  put("", "ux0:", 1, 0, 0);
  lv_keep_folder(&K, 3); // (neither folder there yet)
  lv_keep_folder(&K, 11); // (the same folder: there)
  lv_keep_folder(&K, 4);
  CHECK(find("ux0:/cards/03") && find("ux0:/cards/04") && nnode == 4, "the folders for the copies weren't made, or not once each");
}
static void trimmed(void) {
  wipe();
  put("", "ux0:", 1, 0, 0);
  for (int k = 0; k < 8; k++) if (k != 6) lv_keep_folder(&K, (uint64_t)k); // (6 isn't there: nothing went in it yet)
  char n[48];
  // (1: ten small files, made in no order; 2: just its share; 3: one of 100 KB, the oldest, and two small)
  static const int when[10] = {52, 7, 330, 41, 100007, 12, 2000001, 9, 30000, 8};
  for (int k = 0; k < 10; k++) { snprintf(n, sizeof n, "a%d", when[k]); put("ux0:/cards/01", n, 0, 9000 + k, when[k]); }
  for (int k = 0; k < 4; k++) { snprintf(n, sizeof n, "b%d", k); put("ux0:/cards/02", n, 0, 32768, k); }
  put("ux0:/cards/03", "big", 0, 100000, 1); put("ux0:/cards/03", "s1", 0, 100, 2); put("ux0:/cards/03", "s2.part", 0, 100, 3);
  find("ux0:/cards/01/a8")->held = 1; // (being read this moment)
  listed = 0;
  int gone = lv_keep_trim(&K, rest);
  int left;
  int64_t in1 = held_by("ux0:/cards/01", &left);
  CHECK(in1 == 3 * 32768 && left == 3 && find("ux0:/cards/01/a2000001") && find("ux0:/cards/01/a100007") && find("ux0:/cards/01/a8"),
        "the folder past its share has %d files, %lld KB: not the newest ones and the one in use", left, (long long)in1 / 1024);
  held_by("ux0:/cards/02", &left);
  CHECK(left == 4, "a folder within its share lost %d of its files", 4 - left);
  CHECK(!find("ux0:/cards/03/big") && find("ux0:/cards/03/s1") && find("ux0:/cards/03/s2.part"), "the big old file is still there, or a newer one went");
  CHECK(gone == 8 && removed == 8, "%d files went (%ld), not 8", gone, removed);
  CHECK(lists == 7 && listed == 17 && !unrested, "%d folders read, %ld names, %ld pieces of work with no rest before", lists, listed, unrested);
  removed = 0;
  CHECK(lv_keep_trim(&K, rest) == 0 && removed == 0, "the second time round something went too");
}
static void emptied(void) {
  wipe();
  put("", "ux0:", 1, 0, 0);
  put("ux0:", "cache", 1, 0, 0);
  char n[48];
  for (int d = 0; d < 3; d++) {
    char dir[32];
    snprintf(n, sizeof n, "v%d", d); snprintf(dir, sizeof dir, "ux0:/cache/v%d", d);
    put("ux0:/cache", n, 1, 0, 0);
    if (d < 2) put(dir, "tints.txt", 0, 10, 0);
    for (int k = 0; k < 1500; k++) { snprintf(n, sizeof n, "%08x%08x-168x%d.jpg", k * 77, k, k); put(dir, n, 0, 20000, k); }
  }
  rested = 1; // (whoever calls it has only just begun)
  int all = lv_card_empty("ux0:/cache", "tints.txt", rest);
  int left = 0;
  for (int k = 0; k < nnode; k++) left += node[k].name[0] != 0;
  CHECK(!all && left == 6 && find("ux0:/cache/v0/tints.txt") && find("ux0:/cache/v1/tints.txt") && !find("ux0:/cache/v2"),
        "of 4502 files and 3 folders, %d things are left: not the two that stay and their folders", left);
  CHECK(removed == 4500 && !unrested, "%ld files removed, %ld pieces of work with no rest before", removed, unrested);
  CHECK(listed < 3 * 1500 * 5, "%ld names read to empty folders of 4500 files", listed);
  find("ux0:/cache/v1/tints.txt")->held = 1;
  CHECK(!lv_card_empty("ux0:/cache", NULL, rest) && find("ux0:/cache/v1/tints.txt") && !find("ux0:/cache/v0"), "a file that can't be removed was, or stopped the rest");
  find("ux0:/cache/v1/tints.txt")->held = 0;
  CHECK(lv_card_empty("ux0:/cache", NULL, rest) && !find("ux0:/cache"), "the folder's still there");
  CHECK(lv_card_empty("ux0:/cache", NULL, rest), "no folder there, and that isn't fine");
}
static void sizes(void) {
  wipe();
  put("", "ux0:", 1, 0, 0);
  put("ux0:", "v", 1, 0, 0);
  put("ux0:/v", "Media", 1, 0, 0); put("ux0:/v", "Other", 1, 0, 0); put("ux0:/v/Media", "Deep", 1, 0, 0);
  enum { N = 5000 };
  static char *paths[N + 6];
  static int64_t got[N + 6];
  char n[80];
  for (int k = 0; k < N; k++) {
    snprintf(n, sizeof n, "%d_File.jpg", k);
    put("ux0:/v/Media", n, 0, 1000 + k, k);
    snprintf(n, sizeof n, "ux0:/v/%s/%d_file.JPG", k % 2 ? "Media" : "media", k);
    paths[k] = strdup(n);
  }
  put("ux0:/v/Other", "x.mp4", 0, 5000000000ll, 1);
  put("ux0:/v/Media/Deep", "y.mp4", 0, 77, 1);
  paths[N] = strdup("ux0:/v/Other/x.mp4"); paths[N + 1] = strdup("ux0:/v/Other/gone.mp4"); paths[N + 2] = NULL;
  paths[N + 3] = strdup("ux0:/v/Media/Deep/y.mp4"); paths[N + 4] = strdup("ux0:/nowhere/z.jpg"); paths[N + 5] = strdup("ux0:/v/Other/x.mp4"); // (the same file twice)
  for (int k = 0; k < 6; k++) got[N + k] = 5;
  listed = 0; lists = 0;
  lv_card_sizes(paths, N + 6, got, rest);
  int wrong = 0;
  for (int k = 0; k < N; k++) wrong += got[k] != 1000 + k;
  CHECK(!wrong, "%d of %d files' sizes are wrong", wrong, N);
  CHECK(got[N] == 5000000000ll && got[N + 1] == 0 && got[N + 2] == 0 && got[N + 3] == 77 && got[N + 4] == 0 && got[N + 5] == 5000000000ll,
        "sizes: %lld %lld %lld %lld %lld %lld", (long long)got[N], (long long)got[N + 1], (long long)got[N + 2], (long long)got[N + 3], (long long)got[N + 4], (long long)got[N + 5]);
  CHECK(lists == 3 && listed <= N + 3 && !unrested, "%d folders read, %ld names for %d files, %ld pieces of work with no rest before", lists, listed, N, unrested);
  int64_t want = 77 + 5000000000ll;
  for (int k = 0; k < N; k++) want += 1000 + k;
  int64_t all = lv_card_bytes("ux0:/v", rest);
  CHECK(all == want && !unrested, "everything under a folder: %lld, not %lld", (long long)all, (long long)want);
  CHECK(lv_card_bytes("ux0:/nowhere", rest) == 0, "a folder that isn't there has a size");
  for (int k = 0; k < N + 6; k++) free(paths[k]);
}
int main(void) {
  names(); trimmed(); emptied(); sizes();
  free(node);
  if (!bad) printf("card: ok\n");
  return bad;
}
