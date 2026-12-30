// See dump.h. The layout is the system's own (no headers for it; as vita-parse-core, github.com/xyzz/vita-parse-core, reads it):
// notes named MODULE_INFO, THREAD_INFO and THREAD_REG_INFO, each a count and then its entries. Only what's needed is unpacked,
// as it goes by, and nothing in it is trusted: it was written by a system that was closing something down.
#include "dump.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { NOTE_MOST = 512 << 10, NOTES = 3, UNPACK_MOST = 96 << 20 };
typedef struct { uint8_t *b; size_t n; } Note;
static uint32_t u32(const Note *t, size_t at) { uint32_t v = 0; if (at + 4 <= t->n) memcpy(&v, t->b + at, 4); return v; }
static void word(const Note *t, size_t at, char *out, size_t cap) { size_t k = 0; while (k + 1 < cap && at + k < t->n && t->b[at + k] >= 32 && t->b[at + k] < 127) { out[k] = (char)t->b[at + k]; k++; } out[k] = 0; }

typedef struct { gzFile f; size_t at; } In;
static int take(In *in, void *to, size_t n) { // (to NULL: gone past)
  uint8_t past[4096];
  while (n) {
    const unsigned k = to ? (unsigned)(n < 65536 ? n : 65536) : (unsigned)(n < sizeof past ? n : sizeof past);
    const int got = gzread(in->f, to ? to : past, k);
    if (got <= 0) return 0;
    in->at += (size_t)got; n -= (size_t)got;
    if (to) to = (uint8_t *)to + got;
  }
  return 1;
}
static void notes(In *in, size_t end, Note *t) { // (one part of the file that holds them)
  static const char *const NAME[NOTES] = {"MODULE_INFO", "THREAD_INFO", "THREAD_REG_INFO"};
  while (in->at + 12 <= end) {
    uint32_t h[3]; char name[32] = "";
    if (!take(in, h, 12)) return;
    const size_t nn = ((size_t)h[0] + 3) & ~(size_t)3, nd = ((size_t)h[1] + 3) & ~(size_t)3;
    if (nn > end - in->at || nd > end - in->at - nn) return;
    if (nn && nn < sizeof name) { if (!take(in, name, nn)) return; } else if (!take(in, NULL, nn)) return;
    name[sizeof name - 1] = 0;
    int k = 0;
    while (k < NOTES && strcmp(name, NAME[k])) k++;
    if (k < NOTES && !t[k].b && nd && nd <= NOTE_MOST && (t[k].b = malloc(nd))) { if (!take(in, t[k].b, nd)) return; t[k].n = nd; }
    else if (!take(in, NULL, nd)) return;
  }
}
// (an address, as the part of the module that it's in: "app+1A2B3C". 1: it's the app's own)
static int place(const Note *m, uint32_t pc, const char *own, char *out, size_t cap) {
  size_t at = 8;
  for (uint32_t k = 0, n = u32(m, 4); k < n && at + 0x50 <= m->n; k++) {
    const uint32_t parts = u32(m, at + 0x4C);
    if (parts > 8) break;
    for (uint32_t p = 0; p < parts; p++) {
      const uint32_t from = u32(m, at + 0x50 + p * 0x14 + 8), size = u32(m, at + 0x50 + p * 0x14 + 12);
      if (pc - from >= size) continue;
      char name[28]; word(m, at + 0x24, name, sizeof name);
      const int is = !strcmp(name, own);
      snprintf(out, cap, "%s%s+%X", is ? "app" : name, p ? ".data" : "", (unsigned)(pc - from));
      return is;
    }
    at += 0x50 + parts * 0x14 + 0x10;
  }
  snprintf(out, cap, "%X", (unsigned)pc);
  return 0;
}
static int has(const Note *m, const char *own) {
  size_t at = 8;
  for (uint32_t k = 0, n = u32(m, 4); k < n && at + 0x50 <= m->n; k++) {
    char name[28]; word(m, at + 0x24, name, sizeof name);
    if (!strcmp(name, own)) return 1;
    const uint32_t parts = u32(m, at + 0x4C);
    if (parts > 8) return 0;
    at += 0x50 + parts * 0x14 + 0x10;
  }
  return 0;
}
int lv_dump_read(const char *path, const char *module, char *out, size_t cap) {
  In in = {gzopen(path, "rb"), 0};
  Note t[NOTES] = {{0}};
  uint8_t h[52]; int ok = 0;
  if (cap) out[0] = 0;
  if (!in.f) return 0;
  if (take(&in, h, sizeof h) && !memcmp(h, "\x7f" "ELF\1\1", 6)) {
    uint32_t phoff; uint16_t each, n;
    memcpy(&phoff, h + 28, 4); memcpy(&each, h + 42, 2); memcpy(&n, h + 44, 2);
    uint8_t *ph = each == 32 && n && n <= 4096 && phoff >= in.at && phoff < UNPACK_MOST ? malloc((size_t)n * 32) : NULL;
    if (ph && take(&in, NULL, phoff - in.at) && take(&in, ph, (size_t)n * 32)) {
      for (int k = 0; k < n; k++) { // (its parts, in the order they're in)
        uint32_t type, off, size;
        memcpy(&type, ph + k * 32, 4); memcpy(&off, ph + k * 32 + 4, 4); memcpy(&size, ph + k * 32 + 16, 4);
        if (type != 4 || off < in.at) continue; // (4: notes)
        if (off > UNPACK_MOST || size > UNPACK_MOST || !take(&in, NULL, off - in.at)) break;
        notes(&in, (size_t)off + size, t);
        if (t[0].b && t[1].b && t[2].b) break;
      }
    }
    free(ph);
  }
  gzclose(in.f);
  if (t[0].b && t[1].b && has(&t[0], module)) {
    // (the thread that something went wrong in: the one with a reason for having been stopped)
    size_t at = 8;
    for (uint32_t k = 0, n = u32(&t[1], 4); k < n && at + 0xA0 <= t[1].n; k++) {
      const uint32_t size = u32(&t[1], at), id = u32(&t[1], at + 4), why = u32(&t[1], at + 0x74);
      if (size < 0xA0) break;
      if (why) {
        char name[32], pc[48], lr[48]; uint32_t gone = u32(&t[1], at + 0x9C), back = 0;
        word(&t[1], at + 8, name, sizeof name);
        size_t r = 8;
        for (uint32_t j = 0, m = t[2].b ? u32(&t[2], 4) : 0; j < m && r + 8 + 64 <= t[2].n; j++) {
          const uint32_t len = u32(&t[2], r);
          if (u32(&t[2], r + 4) == id) { back = u32(&t[2], r + 8 + 14 * 4); gone = u32(&t[2], r + 8 + 15 * 4); break; }
          if (len < 72) break;
          r += len;
        }
        place(&t[0], gone, module, pc, sizeof pc); place(&t[0], back, module, lr, sizeof lr);
        snprintf(out, cap, "%s: %X at %s from %s", name[0] ? name : "a thread", (unsigned)why, pc, lr);
        ok = 1;
        break;
      }
      at += size;
    }
  }
  for (int k = 0; k < NOTES; k++) free(t[k].b);
  return ok;
}
