// What the Vita writes down when an app closes by itself, read (src/core/dump.c): a made-up one, laid out as the system does it;
// another app's; and damaged ones, which must be refused quietly
#include "../src/core/dump.c"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
static uint8_t f[1 << 20]; static size_t n;
static void p32(size_t at, uint32_t v) { memcpy(f + at, &v, 4); }
static size_t room(size_t k) { const size_t at = n; memset(f + n, 0, k); n += k; return at; }
static void module(const char *name, uint32_t from, uint32_t size) {
  const size_t at = room(0x50 + 2 * 0x14 + 0x10);
  p32(at + 4, 0x10005); memcpy(f + at + 0x24, name, strlen(name)); p32(at + 0x4C, 2);
  p32(at + 0x50 + 8, from); p32(at + 0x50 + 12, size); p32(at + 0x64 + 8, from + size); p32(at + 0x64 + 12, 0x10000);
}
static void thread(const char *name, uint32_t id, uint32_t why, uint32_t pc) {
  const size_t at = room(0xB0);
  p32(at, 0xB0); p32(at + 4, id); memcpy(f + at + 8, name, strlen(name)); p32(at + 0x74, why); p32(at + 0x9C, pc);
}
static size_t note(const char *name) { const size_t at = room(12 + 16); p32(at, 16); memcpy(f + at + 12, name, strlen(name)); return at; }
static void noted(size_t at) { p32(at + 4, (uint32_t)(n - at - 28)); }
static void made(const char *own, int all) {
  n = 0;
  const size_t h = room(52 + 2 * 32);
  memcpy(f + h, "\x7f" "ELF\1\1\1", 7); p32(28, 52); f[42] = 32; f[44] = 2;
  room(100); // (something else first)
  const size_t from = n;
  size_t at = note("SOMETHING_ELSE"); room(40); noted(at);
  at = note("MODULE_INFO"); p32(room(8) + 4, 3); module("SceLibKernel", 0xE0000000, 0x8000); module(own, 0x81000000, 0x400000); module("SceGxm", 0xE1000000, 0x9000); noted(at);
  at = note("THREAD_INFO"); p32(room(8) + 4, 3); thread("main", 0x40010003, 0, 0xE0000100); thread("np_main", 0x40010005, 0x30004, 0x81123457); thread("tidy", 0x40010007, 0, 0xE0000100); noted(at);
  if (all) { at = note("THREAD_REG_INFO"); p32(room(8) + 4, 2); for (int k = 0; k < 2; k++) { const size_t r = room(0x178); p32(r, 0x178); p32(r + 4, 0x40010003 + 2 * (uint32_t)k); p32(r + 8 + 14 * 4, k ? 0xE1000010 : 1); p32(r + 8 + 15 * 4, k ? 0x81123456 : 2); } noted(at); }
  p32(52, 1); p32(52 + 4, 152); p32(52 + 16, 64); // (a part that isn't notes)
  p32(84, 4); p32(84 + 4, (uint32_t)from); p32(84 + 16, (uint32_t)(n - from));
  room(300000);
}
static int read_(const char *path, const char *own, char *out, size_t cap, size_t len, int plain) {
  if (plain) { FILE *o = fopen(path, "wb"); fwrite(f, 1, len, o); fclose(o); } else { gzFile g = gzopen(path, "wb1"); gzwrite(g, f, (unsigned)len); gzclose(g); }
  return lv_dump_read(path, own, out, cap);
}
int main(void) {
  char p[] = "/tmp/lv_dumpXXXXXX", out[200];
  const int fd = mkstemp(p);
  if (fd < 0) return 1;
  made("Lewd.Vault", 1);
  CHECK(read_(p, "Lewd.Vault", out, sizeof out, n, 0) && !strcmp(out, "np_main: 30004 at app+123456 from SceGxm+10"), "read as \"%s\"", out);
  CHECK(!read_(p, "Other", out, sizeof out, n, 0) && !out[0], "another app's was taken for this one's: \"%s\"", out);
  char few[12]; CHECK(read_(p, "Lewd.Vault", few, sizeof few, n, 0) && strlen(few) == 11, "a short line");
  made("Lewd.Vault", 0);
  CHECK(read_(p, "Lewd.Vault", out, sizeof out, n, 0) && !strcmp(out, "np_main: 30004 at app+123457 from 0"), "with no registers: \"%s\"", out);
  // (cut short, and with bytes changed at random: never out of its own memory, which is the address sanitizer's to see)
  made("Lewd.Vault", 1);
  for (size_t len = 0; len < 1600; len += 37) read_(p, "Lewd.Vault", out, sizeof out, len, 0);
  unsigned r = 7;
  for (int k = 0; k < 1500; k++) {
    made("Lewd.Vault", 1);
    for (int j = 0; j < 1 + k % 9; j++) { r = r * 1103515245u + 12345u; const size_t at = (r >> 8) % 1500; r = r * 1103515245u + 12345u; f[at] = (uint8_t)(k % 3 ? r >> 16 : 0xFF); }
    read_(p, "Lewd.Vault", out, sizeof out, 3000, 1);
  }
  CHECK(!lv_dump_read("/nowhere/at/all", "Lewd.Vault", out, sizeof out), "one that isn't there");
  remove(p);
  if (!bad) printf("dump: ok\n");
  return bad;
}
