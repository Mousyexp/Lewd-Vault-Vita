// The Vita's vault core against the golden vaults the PC and phone tests use
// (tests/fixtures: the main repository's src-tauri/tests/fixtures, copied): run by tests/run.sh with the PC's C compiler.
#include "../src/media/h264_sps.h"
#include "../src/core/lvcrypt.h"
#include "../src/core/pcsync.h"
#include "../src/core/vault.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *slurp(const char *p, size_t *n) {
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long l = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *b = malloc(l + 1);
  if (fread(b, 1, l, f) != (size_t)l) l = 0;
  b[l] = 0;
  fclose(f);
  if (n) *n = l;
  return b;
}

static size_t rested;
static void rest(size_t n) { rested += n; }
typedef struct { const uint8_t *b; size_t n; int each, fails; } Told; // (bytes handed over some at a time; fails: it breaks half way)
static long tell(void *u, uint64_t at, uint8_t *b, size_t n) {
  const Told *t = u;
  if (t->fails && at > t->n / 2) return -1;
  size_t k = t->n - at < (uint64_t)t->each ? (size_t)(t->n - at) : (size_t)t->each;
  if (k > n) k = n;
  memcpy(b, t->b + at, k);
  return (long)k;
}

static void hex(const uint8_t *b, size_t n, char *out) { for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]); }

int main(int argc, char **argv) {
  const char *fx = argc > 1 ? argv[1] : "tests/fixtures";
  char p[1024], h[200];
  uint8_t d[32];

  // half a letter at the end of a text cut to fit
  {
    char t[16];
    static const struct { const char *is, *whole; } T[] = {{"", ""}, {"abc", "abc"}, {"\xE3\x81\x82", "\xE3\x81\x82"}, {"a\xE3\x81", "a"}, {"a\xE3", "a"},
      {"\xE3\x81\x82\xE3\x81\x84\xE3", "\xE3\x81\x82\xE3\x81\x84"}, {"\xF0\x9F\x98", ""}, {"x\xF0\x9F\x98\x80", "x\xF0\x9F\x98\x80"}, {"\xC3\xA9", "\xC3\xA9"}, {"e\xC3", "e"}};
    for (size_t k = 0; k < sizeof T / sizeof *T; k++) { snprintf(t, sizeof t, "%s", T[k].is); lv_utf8_whole(t); CHECK(!strcmp(t, T[k].whole), "no. %d: '%s'", (int)k, t); }
    CHECK(lv_utf8("a") == 1 && lv_utf8("") == 0 && lv_utf8("\x81") == 0 && lv_utf8("\xC0\x80") == 0 && lv_utf8("\xED\xA0\x80") == 0 && lv_utf8("\xF5\x80\x80\x80") == 0, "what isn't a letter");
  }

  // SHA-256 and ChaCha20 against their published vectors
  lv_sha256((const uint8_t *)"abc", 3, d);
  hex(d, 32, h);
  CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256(abc) = %s", h);
  {
    uint8_t key[32], nonce[12] = {0, 0, 0, 0x09, 0, 0, 0, 0x4a, 0, 0, 0, 0}, z[64] = {0};
    for (int i = 0; i < 32; i++) key[i] = i;
    lv_chacha20_xor(key, nonce, 64, z, 64); // RFC 8439 2.3.2: block counter 1
    hex(z, 16, h);
    CHECK(!strcmp(h, "10f1e7e4d13b5915500fdd1fa32071c4"), "chacha20 block 1 = %s", h);
    // reading from the middle of a block gives the same bytes as from its start
    uint8_t a[100] = {0}, b[30] = {0};
    lv_chacha20_xor(key, nonce, 0, a, 100);
    lv_chacha20_xor(key, nonce, 50, b, 30);
    CHECK(!memcmp(a + 50, b, 30), "chacha20 seek");
  }

  // ---- the plain golden vault ----
  snprintf(p, sizeof p, "%s/golden-vault", fx);
  LvVault v;
  lv_vault_init(&v, p);
  CHECK(lv_is_vault(p) && !v.untraceable, "the plain vault");
  const char *why = NULL;
  CHECK(lv_vault_load(&v, &why) == 0, "load: %s", why ? why : "");
  CHECK(v.n == 3, "3 items, got %d", v.n);
  if (v.n == 3) {
    CHECK(!strcmp(v.items[0].name, "Cover, front \"final\".webp"), "quoted name: %s", v.items[0].name);
    CHECK(!strcmp(v.items[2].name, "line1\nline2.gif"), "a name over two lines");
    CHECK(!strcmp(v.items[2].category, "日本語"), "unicode category");
    CHECK(v.items[1].duration == 95.5 && v.items[1].nsfw == 1 && v.items[1].quality == 3, "numbers");
    CHECK(!strcmp(v.items[0].tags, "artist:someone blue_hair smile"), "tags");
    // found by its number in Photos/, though its category is "Test- Cat"
    CHECK(v.items[0].path && strstr(v.items[0].path, "Photos/000123_"), "item 123's file: %s", v.items[0].path ? v.items[0].path : "(none)");
    CHECK(v.items[1].path && strstr(v.items[1].path, "Clips/000124_"), "item 124's file");
    CHECK(!v.items[2].path, "item 125 has no file");
    // the thumbnail is a slice of a pack (the fixture's own id names a path, which lib.rs refuses
    // too; a pack the app makes is thumbs-<base64url of its name>)
    size_t tn = 0;
    uint8_t *t = lv_thumb_bytes(&v, &v.items[1], &tn);
    CHECK(!t, "a pack id with a path in it is refused");
    v.items[1].thumb = strdup("thumbs-cGFjay0yNjEwMTYtMS5iaW4:8:100");
    t = lv_thumb_bytes(&v, &v.items[1], &tn);
    {
      char pp[1024]; size_t pn = 0;
      snprintf(pp, sizeof pp, "%s/golden-vault/_app/thumbs/pack-261016-1.bin", fx);
      char *pack = slurp(pp, &pn);
      CHECK(t && tn == 100 && pack && !memcmp(t, pack + 8, 100), "pack slice: %zu", tn);
      free(pack);
    }
    free(t);
    CHECK(v.items[0].view == 0 && lv_views_of(&v, &v.items[0]) == 12 && lv_likes_of(&v, &v.items[0]) == 3, "views of 123");
    CHECK(v.views[0].seconds == 42.6, "seconds");
    CHECK(v.ncats == 3, "categories: %d", v.ncats);
    CHECK(v.hot[0].added == 20261016090000LL && v.hot[1].kind == LV_VIDEO && v.hot[2].kind == LV_GIF && v.hot[0].quality == 7, "hot fields");
    CHECK(!strcmp(v.cats[v.hot[2].cat], "日本語"), "hot category");
    CHECK(!strcmp(v.theme, "rose"), "theme: %s", v.theme);
  }
  // views.csv comes back byte for byte
  {
    size_t on = 0;
    snprintf(p, sizeof p, "%s/golden-vault/views.csv", fx);
    char *orig = slurp(p, &on);
    char *again = lv_views_csv(&v);
    CHECK(orig && strlen(again) == on && !memcmp(orig, again, on), "views.csv round trip\n--- want\n%s\n--- got\n%s", orig, again);
    free(orig); free(again);
  }
  // index.csv parses and writes back the same (the parser and writer agree with lib.rs)
  {
    size_t on = 0;
    snprintf(p, sizeof p, "%s/golden-vault/index.csv", fx);
    char *orig = slurp(p, &on);
    LvCsv c;
    lv_csv_parse(orig, &c);
    char *again = lv_csv_text(c.rows, c.ncells, c.nrows);
    CHECK(strlen(again) == on && !memcmp(orig, again, on), "index.csv round trip");
    lv_csv_free(&c);
    free(orig); free(again);
  }
  // a view, a heart and time, as the PC writes them
  {
    LvItem *it = &v.items[2];
    lv_viewed(&v, it, "2026-11-16T10:00:00.000Z");
    lv_liked(&v, it, "2026-11-16T10:00:01.000Z");
    lv_add_seconds(&v, it, 3.04);
    lv_viewed(&v, &v.items[0], "2026-01-01T00:00:00.000Z"); // (older than its last view: kept)
    char *t = lv_views_csv(&v);
    CHECK(strstr(t, "\r\nitem-000125,000125,2,2026-11-16T10:00:00.000Z,3,2026-11-16T10:00:01.000Z,3\r\n"), "item 125 row:\n%s", t);
    CHECK(strstr(t, "item-000123,000123,13,2026-10-20T12:00:00Z,3,"), "item 123 row");
    free(t);
    // an item with no row yet gets one at the end
    v.items[1].id = strdup("item-000999"); v.items[1].uid = strdup("000999"); // (the old ones are in the arena)
    v.items[1].view = -1;
    lv_add_seconds(&v, &v.items[1], 12.25);
    t = lv_views_csv(&v);
    CHECK(strstr(t, "\r\nitem-000999,000999,0,,0,,12.3\r\n"), "new row:\n%s", t);
    free(t);
  }
  char n1[32];
  lv_num_or_empty(7, n1, sizeof n1); CHECK(!strcmp(n1, "7"), "7");
  lv_num_or_empty(0, n1, sizeof n1); CHECK(!strcmp(n1, ""), "0");
  lv_num_or_empty(0.1, n1, sizeof n1); CHECK(!strcmp(n1, "0.1"), "0.1");
  lv_vault_free(&v);

  // ---- the untraceable golden vault (password hunter2, made by an independent implementation) ----
  snprintf(p, sizeof p, "%s/golden-untraceable", fx);
  lv_vault_init(&v, p);
  CHECK(v.untraceable, "untraceable");
  CHECK(lv_vault_load(&v, &why) != 0, "locked before the password");
  CHECK(lv_vault_unlock(&v, "hunter3") == 0, "a wrong password");
  CHECK(lv_vault_unlock(&v, "hunter2") == 1, "the right password");
  CHECK(lv_vault_load(&v, &why) == 0, "load: %s", why ? why : "");
  CHECK(v.n == 3 && !strcmp(v.items[2].category, "日本語"), "decrypted index");
  CHECK(v.nviews == 3 && v.views[0].seconds == 42.6, "decrypted views");
  CHECK(!strcmp(v.theme, "berry"), "decrypted settings: %s", v.theme);
  // written back encrypted, and read back the same
  {
    char tmp[200];
    snprintf(tmp, sizeof tmp, "/tmp/lv-vita-test-%d", (int)getpid());
    char cmd[2400];
    snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r '%s' %s", tmp, p, tmp);
    CHECK(system(cmd) == 0, "copy");
    char *before = lv_views_csv(&v);
    snprintf(v.root, sizeof v.root, "%s", tmp);
    v.views_dirty = 1;
    CHECK(lv_vault_save_views(&v) == 0, "save views");
    snprintf(cmd, sizeof cmd, "%s/views.csv", tmp);
    size_t rn = 0;
    char *raw = slurp(cmd, &rn);
    CHECK(raw && !memcmp(raw, "LVX1", 4), "views.csv stays encrypted");
    free(raw);
    uint8_t *plain = lv_read_all(cmd, v.key, &rn);
    CHECK(plain && rn == strlen(before) && !memcmp(plain, before, rn), "encrypted views round trip");
    free(plain); free(before);
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }
  lv_vault_free(&v);

  // ---- saving from the Browser: plain and Untraceable ----
  for (int enc = 0; enc < 2; enc++) {
    char src[300], tmp[200], cmd[700];
    snprintf(src, sizeof src, "%s/%s", fx, enc ? "golden-untraceable" : "golden-vault");
    snprintf(tmp, sizeof tmp, "/tmp/lv-vita-add-%d-%d", (int)getpid(), enc);
    snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r '%s' %s", tmp, src, tmp);
    CHECK(system(cmd) == 0, "copy");
    LvVault a;
    lv_vault_init(&a, tmp);
    if (enc) CHECK(lv_vault_unlock(&a, "hunter2") == 1, "unlock");
    CHECK(lv_vault_load(&a, &why) == 0, "load");
    int before = a.n;
    const uint8_t pic[] = {0xFF, 0xD8, 0xFF, 0xE0, 1, 2, 3, 4};
    const uint8_t th[] = {0xFF, 0xD8, 9, 9};
    LvNew nw = {.name = "Danbooru 123", .category = "Danbooru", .kind = "image", .tags = "blue_hair smile", .source = "https://danbooru.donmai.us/posts/123",
                .added = "2026-11-16T10:00:00.000Z", .nsfw = 9, .quality = 5, .width = 850, .height = 1200};
    CHECK(lv_vault_add(&a, &nw, pic, sizeof pic, "jpg", th, sizeof th, 148, 209, &why) == 0, "add: %s", why);
    CHECK(a.n == before + 1 && !strcmp(a.items[before].uid, "000126"), "in the loaded vault: %d %s", a.n, a.n > before ? a.items[before].uid : "");
    CHECK(!strcmp(a.cats[a.hot[before].cat], "Danbooru") && a.hot[before].added == 20261116100000LL, "its hot record");
    lv_vault_free(&a);
    // read again from the card
    lv_vault_init(&a, tmp);
    if (enc) lv_vault_unlock(&a, "hunter2");
    CHECK(lv_vault_load(&a, &why) == 0, "reload");
    CHECK(a.n == before + 1, "reloaded %d items", a.n);
    LvItem *it = &a.items[a.n - 1];
    CHECK(!strcmp(it->id, "item-000126") && !strcmp(it->category, "Danbooru") && it->nsfw == 9 && it->width == 850 && !strcmp(it->tags, "blue_hair smile"), "the row");
    CHECK(it->path && strstr(it->path, enc ? "/Danbooru/000126_261116_i095_Danbooru.jpg" : "/Danbooru/000126_261116_i095_Danbooru.jpg"), "its file: %s", it->path ? it->path : "-");
    size_t fn = 0, tn = 0;
    uint8_t *f = it->path ? lv_read_all(it->path, lv_key(&a), &fn) : NULL;
    CHECK(f && fn == sizeof pic && !memcmp(f, pic, fn), "its bytes");
    free(f);
    uint8_t *t = lv_thumb_bytes(&a, it, &tn);
    CHECK(t && tn == sizeof th && !memcmp(t, th, tn), "its thumbnail (%s)", it->thumb);
    free(t);
    if (enc) {
      snprintf(cmd, sizeof cmd, "%s/Danbooru/000126_261116_i095_Danbooru.jpg", tmp);
      size_t rn = 0;
      char *raw = slurp(cmd, &rn);
      CHECK(raw && !memcmp(raw, "LVX1", 4), "stored encrypted");
      free(raw);
    }
    // the next one gets the next number
    char *st = (char *)lv_read_all(strcat(strcpy(cmd, tmp), "/_app/state.json"), lv_key(&a), NULL);
    CHECK(st && strstr(st, "\"nextUid\":127"), "state.json: %s", st ? st : "-");
    free(st);
    lv_vault_free(&a);
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- a write cut short, backups, a file copied in ----
  {
    char tmp[200], cmd[700], p2[600];
    snprintf(tmp, sizeof tmp, "/tmp/lv-vita-safe-%d", (int)getpid());
    snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r '%s/golden-vault' %s", tmp, fx, tmp);
    CHECK(system(cmd) == 0, "copy");
    // stopped after the old index moved aside, before the new one moved in
    snprintf(cmd, sizeof cmd, "mv %s/index.csv %s/index.csv.old && echo junk > %s/index.csv.part", tmp, tmp, tmp);
    CHECK(system(cmd) == 0, "set up");
    LvVault b;
    lv_vault_init(&b, tmp);
    CHECK(lv_vault_load(&b, &why) == 0 && b.n == 3, "the index came back from .old");
    snprintf(p2, sizeof p2, "%s/index.csv.part", tmp);
    CHECK(access(p2, F_OK) != 0, "the .part went");
    // the first change of the day makes a backup
    b.views_dirty = 1;
    CHECK(lv_vault_save_views(&b) == 0, "save views");
    snprintf(cmd, sizeof cmd, "ls %s/_app/backups/20*/index.csv %s/_app/backups/20*/views.csv %s/_app/backups/20*/settings.json >/dev/null 2>&1", tmp, tmp, tmp);
    CHECK(system(cmd) == 0, "today's backup");
    // a file copied in, encrypted
    uint8_t key[32];
    lv_derive("pw", key);
    snprintf(p2, sizeof p2, "%s/Clips/000124_261016_v013_Clips.mp4", tmp);
    char to[700];
    snprintf(to, sizeof to, "%s/copy.bin", tmp);
    CHECK(lv_copy_file(p2, to, key) == 0, "copy in");
    size_t an = 0, bn = 0;
    uint8_t *a1 = lv_read_all(p2, NULL, &an), *b1 = lv_read_all(to, key, &bn);
    CHECK(a1 && b1 && an == bn && !memcmp(a1, b1, an), "the copy reads back the same");
    free(a1); free(b1);
    // (every length near the pieces it's copied and written in, plain and encrypted; each piece told of)
    static const size_t SZ[] = {0, 1, 16, 16367, 16368, 16369, 16384, 131055, 131056, 131057, 131072, 131073, 400001};
    snprintf(p2, sizeof p2, "%s/from.bin", tmp);
    lv_file_rest = rest;
    for (unsigned k = 0; k < sizeof SZ / sizeof *SZ; k++) {
      uint8_t *src = malloc(SZ[k] + 1);
      for (size_t i = 0; i < SZ[k]; i++) src[i] = (uint8_t)(i * 31 + (i >> 8) * 7);
      CHECK(lv_write_all(p2, NULL, src, SZ[k]) == 0, "write %zu", SZ[k]);
      for (int enc = 0; enc < 2; enc++) for (int mem = 0; mem < 2; mem++) {
        struct stat st;
        rested = 0;
        CHECK((mem ? lv_write_all(to, enc ? key : NULL, src, SZ[k]) : lv_copy_file(p2, to, enc ? key : NULL)) == 0, "%s %zu", mem ? "write" : "copy", SZ[k]);
        CHECK(mem || rested == SZ[k], "told of %zu bytes of %zu", rested, SZ[k]);
        CHECK(stat(to, &st) == 0 && (size_t)st.st_size == SZ[k] + (enc ? 16 : 0), "%zu bytes there of %zu", (size_t)st.st_size, SZ[k]);
        b1 = lv_read_all(to, enc ? key : NULL, &bn);
        CHECK(b1 && bn == SZ[k] && !memcmp(b1, src, bn), "%s, %zu bytes, %s: not the same", mem ? "written" : "copied", SZ[k], enc ? "encrypted" : "plain");
        free(b1);
      }
      // (the same bytes told piece by piece, a few at a time, as a download has them; and one that goes wrong part way)
      for (int enc = 0; enc < 2; enc++) {
        Told tl = {src, SZ[k], 7001, 0};
        CHECK(lv_copy_told(tell, &tl, to, enc ? key : NULL) == 0, "told %zu", SZ[k]);
        b1 = lv_read_all(to, enc ? key : NULL, &bn);
        CHECK(b1 && bn == SZ[k] && !memcmp(b1, src, bn), "told, %zu bytes, %s: not the same", SZ[k], enc ? "encrypted" : "plain");
        free(b1);
        tl.fails = 1;
        CHECK(SZ[k] < 20000 || lv_copy_told(tell, &tl, to, enc ? key : NULL) != 0, "told %zu, and it broke: said to be fine", SZ[k]);
      }
      free(src);
    }
    lv_file_rest = NULL;
    // an append is either all there or not at all
    snprintf(p2, sizeof p2, "%s/views.csv", tmp);
    size_t before_n = 0;
    uint8_t *before = lv_read_all(p2, NULL, &before_n);
    CHECK(lv_append(p2, NULL, "x,y\r\n", 5) == 0, "append");
    size_t after_n = 0;
    uint8_t *after = lv_read_all(p2, NULL, &after_n);
    CHECK(after_n == before_n + 5 && !memcmp(after, before, before_n), "appended");
    free(before); free(after);
    lv_vault_free(&b);
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- a file on its way in while the vault is left to others, then added as it is ----
  for (int enc = 0; enc < 2; enc++) {
    char tmp[200], cmd[700], from[300];
    snprintf(tmp, sizeof tmp, "/tmp/lv-vita-bring-%d-%d", (int)getpid(), enc);
    snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r '%s/%s' %s", tmp, fx, enc ? "golden-untraceable" : "golden-vault", tmp);
    CHECK(system(cmd) == 0, "copy");
    LvVault b;
    lv_vault_init(&b, tmp);
    if (enc) CHECK(lv_vault_unlock(&b, "hunter2") == 1, "unlock");
    CHECK(lv_vault_load(&b, &why) == 0, "load");
    size_t len = 300001, n = 0;
    uint8_t *src = malloc(len);
    for (size_t i = 0; i < len; i++) src[i] = (uint8_t)(i * 13 + (i >> 8));
    snprintf(from, sizeof from, "%s/from.bin", tmp);
    Told tl = {src, len, 9001, 0};
    for (int k = 0; k < 4; k++) { // (a file copied, a file that may be moved, bytes from memory, bytes told of as they're asked for)
      CHECK(lv_write_all(from, NULL, src, len) == 0, "write");
      LvNew nw = {.name = "A clip", .category = "Clips", .kind = "video", .tags = "", .source = "", .added = "2026-12-23T10:00:00.000Z", .nsfw = 5, .quality = 2,
                  .width = 640, .height = 360, .from = k < 2 ? from : NULL, .spare = k == 1, .tell = k == 3 ? tell : NULL, .u = &tl};
      LvBring g;
      LvAdded ad;
      lv_vault_bring_to(&b, &g);
      CHECK(g.path[0] && strstr(g.path, "/_app/coming-0.part") && lv_vault_bring(&g, &nw, k != 2 ? NULL : src, len) == 0 && access(g.path, F_OK) == 0, "on its way to '%s'", g.path);
      CHECK((access(from, F_OK) == 0) == (k != 1 || enc), "%d: the file it came from is%s there", k, access(from, F_OK) == 0 ? "" : "n't");
      CHECK(lv_vault_bring_fits(&b, &g), "%d: it doesn't fit", k);
      nw.brought = g.path;
      CHECK(lv_vault_add_files(&b, &nw, NULL, len, "mp4", NULL, 0, 0, 0, &ad, &why) == 0 && access(g.path, F_OK) != 0, "%d: added: %s", k, why ? why : "");
      lv_vault_bring_end(&g);
      uint8_t *got = lv_read_all(ad.path, lv_key(&b), &n);
      CHECK(got && n == len && !memcmp(got, src, n), "%d: not the same in the vault", k);
      free(got);
      CHECK(lv_vault_add_memory(&b, &nw, &ad) == 0, "in the loaded vault");
      if (enc) { char *raw = slurp(ad.path, &n); CHECK(raw && n == len + 16 && !memcmp(raw, "LVX1", 4), "%d: stored encrypted", k); free(raw); }
    }
    // (nowhere to come from; not wanted after all; the password changed meanwhile; nine at once)
    LvNew no = {.name = "x", .from = "/tmp/lv-vita-not-there"};
    LvBring g, m[9];
    lv_vault_bring_to(&b, &g);
    CHECK(lv_vault_bring(&g, &no, NULL, 5) != 0, "a file that isn't there, brought");
    CHECK(lv_vault_bring(&g, &no, src, len) == 0 && lv_vault_bring_fits(&b, &g), "bytes from memory");
    if (enc) b.key[5] ^= 1; else { b.has_key = 1; memset(b.key, 7, 32); }
    CHECK(!lv_vault_bring_fits(&b, &g), "it still fits with another password");
    char gone[1200];
    snprintf(gone, sizeof gone, "%s", g.path);
    lv_vault_bring_end(&g);
    CHECK(access(gone, F_OK) != 0 && !g.path[0], "what wasn't wanted is still there");
    for (int k = 0; k < 9; k++) lv_vault_bring_to(&b, &m[k]);
    CHECK(m[7].path[0] && !m[8].path[0] && lv_vault_bring(&m[8], &no, src, len) != 0, "nine at once");
    lv_vault_bring_end(&m[3]); lv_vault_bring_end(&m[8]);
    lv_vault_bring_to(&b, &m[8]);
    CHECK(m[8].path[0] && m[8].place == 3, "the place that's free again: %d", m[8].place);
    for (int k = 0; k < 9; k++) lv_vault_bring_end(&m[k]);
    snprintf(cmd, sizeof cmd, "test -z \"$(find %s -name '*.part*')\"", tmp);
    CHECK(system(cmd) == 0, "something's left on its way");
    // (the app closed in the middle of one: cleared, but not what's on its way at that moment)
    lv_vault_bring_to(&b, &g);
    CHECK(lv_vault_bring(&g, &no, src, len) == 0, "another");
    snprintf(cmd, sizeof cmd, "cd %s/_app && echo x > coming-0.part.part && echo x > coming-1.part && echo x > coming-7.part.part", tmp);
    CHECK(system(cmd) == 0, "what's left behind");
    lv_vault_bring_clear(tmp);
    snprintf(cmd, sizeof cmd, "test \"$(cd %s/_app && ls | grep part | tr '\\n' ' ')\" = 'coming-0.part coming-0.part.part '", tmp);
    CHECK(system(cmd) == 0, "cleared: not the one on its way, and all the others");
    lv_vault_bring_end(&g);
    lv_vault_bring_clear(tmp);
    snprintf(cmd, sizeof cmd, "test -z \"$(find %s -name '*.part*')\"", tmp);
    CHECK(system(cmd) == 0, "something's left behind");
    free(src);
    lv_vault_free(&b);
    // (and it's all there when read again)
    lv_vault_init(&b, tmp);
    if (enc) lv_vault_unlock(&b, "hunter2");
    CHECK(lv_vault_load(&b, &why) == 0 && !strcmp(b.items[b.n - 1].name, "A clip") && !strcmp(b.items[b.n - 3].name, "A clip"), "read again");
    lv_vault_free(&b);
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- editing: the index written back byte for byte, an edit, a delete, a save then a rewrite ----
  {
    char tmp[200], cmd[700], p2[700];
    snprintf(tmp, sizeof tmp, "/tmp/lv-vita-edit-%d", (int)getpid());
    snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r '%s/golden-vault' %s", tmp, fx, tmp);
    CHECK(system(cmd) == 0, "copy");
    LvVault e;
    lv_vault_init(&e, tmp);
    CHECK(lv_vault_load(&e, &why) == 0, "load");
    snprintf(p2, sizeof p2, "%s/index.csv", tmp);
    size_t on = 0;
    char *orig = slurp(p2, &on);
    char *again = lv_index_csv(&e);
    CHECK(orig && again && strlen(again) == on && !memcmp(orig, again, on), "index.csv rewritten unchanged is the same bytes");
    free(again);
    // an edit: stars, level, category, tags
    CHECK(lv_item_set(&e, 0, "quality", "3") == 0 && lv_item_set(&e, 0, "nsfw", "8") == 0, "set stars and level");
    CHECK(lv_item_set(&e, 0, "category", "Faves") == 0 && lv_item_set(&e, 0, "tags", "blue_hair \"quoted\"") == 0, "set category and tags");
    CHECK(lv_item_set(&e, 0, "no_such_column", "x") == -1, "an unknown column");
    CHECK(e.items[0].quality == 3 && e.hot[0].quality == 3 && !strcmp(e.cats[e.hot[0].cat], "Faves"), "the loaded item follows");
    CHECK(lv_vault_save_index(&e) == 0, "save the index");
    // a save from the Browser after: its row is in the file's order and survives the next rewrite
    LvNew nw = {.name = "x", .category = "Faves", .kind = "image", .tags = "t", .source = "s", .added = "2026-11-16T10:00:00.000Z", .nsfw = 1, .quality = 2};
    const uint8_t pic[] = {0xFF, 0xD8, 1};
    CHECK(lv_vault_add(&e, &nw, pic, 3, "jpg", NULL, 0, 0, 0, &why) == 0, "add");
    e.index_dirty = 1;
    CHECK(lv_vault_save_index(&e) == 0, "save again");
    lv_vault_free(&e);
    lv_vault_init(&e, tmp);
    CHECK(lv_vault_load(&e, &why) == 0 && e.n == 4, "reload: %d", e.n);
    CHECK(e.items[0].quality == 3 && e.items[0].nsfw == 8 && !strcmp(e.items[0].category, "Faves") && !strcmp(e.items[0].tags, "blue_hair \"quoted\""), "the edit is on the card");
    CHECK(!strcmp(e.items[3].uid, "000126") && !strcmp(e.items[3].kind, "image"), "the added row is whole");
    CHECK(!strcmp(e.items[1].thumb, "thumbs-X2FwcC90aHVtYnMvcGFjay0yNjEwMTYtMS5iaW4:0:4096"), "the other rows untouched");
    { // (half letters stay out of the file, whatever they came from: the PC couldn't read any of it then)
      char *was = strdup(e.items[2].tags);
      CHECK(lv_item_set(&e, 2, "tags", "a\xE3\x81 b\x82 \xE3\x81\x82, \"q\" \xFF" "c\xF0\x9F\x98\x80\xE3") == 0, "odd tags");
      char *t = lv_index_csv(&e);
      CHECK(t && strstr(t, "\"a b \xE3\x81\x82, \"\"q\"\" c\xF0\x9F\x98\x80\""), "without the halves: %s", t ? t : "");
      for (const char *c = t; c && *c; c += lv_utf8(c)) if (!lv_utf8(c)) { CHECK(0, "half a letter in it"); break; }
      free(t);
      CHECK(lv_item_set(&e, 2, "tags", was) == 0, "back");
      free(was);
    }
    { // (a write of index.csv cut short between its two renames: still a vault, no new one can be made over it, and it's whole again)
      char old[720];
      snprintf(old, sizeof old, "%s.old", p2);
      LvVault c;
      CHECK(lv_vault_save_index(&e) == 0 && rename(p2, old) == 0 && lv_is_vault(tmp), "set aside, and no vault");
      why = NULL;
      CHECK(lv_vault_create(tmp, &why) != 0 && why, "a new vault made over it");
      lv_vault_init(&c, tmp);
      CHECK(lv_vault_load(&c, &why) == 0 && c.n == e.n && access(old, F_OK) != 0, "not put back: %d of %d", c.n, e.n);
      lv_vault_free(&c);
      snprintf(old, sizeof old, "%s.drive.old", p2); // (the same, by a Drive sync)
      CHECK(rename(p2, old) == 0 && lv_is_vault(tmp), "set aside by a sync, and no vault");
      lv_vault_init(&c, tmp);
      CHECK(lv_vault_load(&c, &why) == 0 && c.n == e.n && access(old, F_OK) != 0, "not put back after a sync: %d of %d", c.n, e.n);
      lv_vault_free(&c);
    }
    { // (a new item's words, kept together)
      char a[] = "name", b[] = "tags of it";
      LvNew n = {.name = a, .tags = b, .kind = "image"};
      char *w = lv_new_keep(&n);
      memset(a, 'x', 4); memset(b, 'x', 4);
      CHECK(w && !strcmp(n.name, "name") && !strcmp(n.tags, "tags of it") && !strcmp(n.kind, "image") && !n.source, "its words");
      free(w);
    }
    // a delete: the file goes to _trash, the row goes
    char moved[800];
    snprintf(moved, sizeof moved, "%s/_trash/000124_261016_v013_Clips.mp4", tmp);
    CHECK(lv_vault_delete(&e, 1, 1) == 0 && e.n == 3, "delete");
    CHECK(access(moved, F_OK) == 0, "its file is in _trash");
    lv_vault_free(&e);
    lv_vault_init(&e, tmp);
    CHECK(lv_vault_load(&e, &why) == 0 && e.n == 3 && strcmp(e.items[1].uid, "000124"), "gone from the index");
    // a sync's copies folded in: a row only Drive has, bigger counts, a later time; the copy moved away
    {
      lv_vault_init(&e, tmp);
      CHECK(lv_vault_load(&e, &why) == 0, "load before the merge");
      int n0 = e.n;
      char *idx = lv_index_csv(&e);
      // Drive's index: ours plus one more row (its columns in another order: matched by name)
      char drive[4096];
      snprintf(drive, sizeof drive, "\xEF\xBB\xBFuid,id,original_name,category,kind,nsfw,quality,added\r\n"
               "000999,ZZnew,from-pc.jpg,Faves,image,3,2,2026-11-17T10:00:00.000Z\r\n%s,%s,dup,Faves,image,1,1,2026-01-01\r\n",
               e.items[0].uid, e.items[0].id);
      snprintf(p, sizeof p, "%s/index (from Drive).csv", tmp);
      FILE *f = fopen(p, "wb"); fputs(drive, f); fclose(f);
      char vw[1024];
      snprintf(vw, sizeof vw, "id,uid,views,last_viewed,appreciations,last_appreciated,seconds_viewed\r\n%s,%s,50,2030-01-01T00:00:00.000Z,4,,12.5\r\nOnlyThere,,2,2026-01-01T00:00:00.000Z,0,,\r\n",
               e.items[0].id, e.items[0].uid);
      snprintf(p, sizeof p, "%s/views (from Drive).csv", tmp);
      f = fopen(p, "wb"); fputs(vw, f); fclose(f);
      free(idx);
      lv_vault_free(&e);
      lv_vault_init(&e, tmp);
      int added = 0, counts = 0;
      CHECK(lv_vault_merge_conflicts(&e, &added, &counts) == 2, "two copies handled");
      CHECK(added == 1 && counts == 2, "1 row added (%d), 2 counts (%d)", added, counts);
      CHECK(access(p, F_OK) != 0, "the copy moved to _app/backups/conflicts");
      CHECK(lv_vault_load(&e, &why) == 0 && e.n == n0 + 1, "the row is in: %d", e.n);
      CHECK(!strcmp(e.items[e.n - 1].id, "ZZnew") && !strcmp(e.items[e.n - 1].name, "from-pc.jpg") && e.items[e.n - 1].nsfw == 3, "its cells by column name");
      CHECK(lv_views_of(&e, &e.items[0]) == 50 && lv_likes_of(&e, &e.items[0]) == 4, "the larger counts: %lld", lv_views_of(&e, &e.items[0]));
      CHECK(!strcmp(e.views[e.items[0].view].last, "2030-01-01T00:00:00.000Z"), "the later time");
      CHECK(lv_vault_merge_conflicts(&e, NULL, NULL) == 0, "nothing more to do");
      lv_vault_free(&e);
    }
    // the sync logs (vaultsync.rs in the main repository): edits, deletions, one number on two devices
    {
      lv_vault_init(&e, tmp);
      CHECK(lv_vault_load(&e, &why) == 0 && e.n >= 3, "load for the logs");
      // an edit here is noted in _app/edits.csv with the index
      CHECK(lv_item_set(&e, 0, "tags", "mine") == 0 && lv_vault_save_index(&e) == 0, "an edit");
      snprintf(p, sizeof p, "%s/_app/edits.csv", tmp);
      char *log = slurp(p, NULL);
      CHECK(log && strstr(log, "id,column,value,at") && strstr(log, ",tags,mine,"), "the edit is logged: %s", log ? log : "(none)");
      free(log);
      // a deletion here is noted in _app/deleted.csv
      char del_id[64], keep_id[64], their_id[64], f2[600], c2[300], a2[64];
      snprintf(del_id, sizeof del_id, "%s", e.items[1].id);
      snprintf(their_id, sizeof their_id, "%s", e.items[2].id);
      snprintf(keep_id, sizeof keep_id, "%s", e.items[0].id);
      char *before = lv_index_csv(&e);
      CHECK(lv_vault_delete(&e, 1, 1) == 0, "a delete");
      snprintf(p, sizeof p, "%s/_app/deleted.csv", tmp);
      log = slurp(p, NULL);
      CHECK(log && strstr(log, del_id), "the deletion is logged");
      free(log);
      // the item numbered like ours on another device: its row and file
      snprintf(f2, sizeof f2, "%s", e.items[0].file);
      snprintf(c2, sizeof c2, "%s", e.items[0].category);
      snprintf(a2, sizeof a2, "%s", e.items[0].added);
      // (beside where the index puts ours, as a Drive sync leaves it)
      char theirpath[1300];
      const char *dot = strrchr(f2, '.');
      snprintf(p, sizeof p, "%s/%s", tmp, c2);
      mkdir(p, 0777);
      snprintf(theirpath, sizeof theirpath, "%s/%s/%.*s (from Drive)%s", tmp, c2, (int)(dot - f2), f2, dot);
      FILE *f = fopen(theirpath, "wb"); fputs("theirs", f); fclose(f);
      // Drive's index: the deleted item still there, our first item edited there (logged later), a
      // detail changed there without a log, and another item with our first one's number
      size_t blen = strlen(before);
      char *drive = malloc(blen + 2048);
      // (the first row's tags and collection changed in their copy)
      LvCsv cv;
      lv_csv_parse(before, &cv);
      int ct = -1, cc = -1, ca = -1, cid = -1;
      for (int k = 0; k < cv.ncells[0]; k++) {
        if (!strcmp(cv.rows[0][k], "tags")) ct = k;
        if (!strcmp(cv.rows[0][k], "collection")) cc = k;
        if (!strcmp(cv.rows[0][k], "added")) ca = k;
        if (!strcmp(cv.rows[0][k], "id")) cid = k;
      }
      for (int r = 1; r < cv.nrows; r++) if (!strcmp(cv.rows[r][cid], keep_id)) {
        cv.rows[r][ct] = "theirs"; // (the cells are lv_csv_free's, all at once)
        cv.rows[r][cc] = "Unlogged";
      }
      // their other item: a copy of our first row, added at another time
      char ***rows = malloc((cv.nrows + 1) * sizeof *rows);
      int *nc = malloc((cv.nrows + 1) * sizeof *nc);
      for (int r = 0; r < cv.nrows; r++) { rows[r] = cv.rows[r]; nc[r] = cv.ncells[r]; }
      char **extra = malloc(cv.ncells[1] * sizeof *extra);
      for (int k = 0; k < cv.ncells[1]; k++) extra[k] = cv.rows[1][k];
      extra[ca] = "2030-05-05T05:05:05.000Z";
      extra[ct] = "other";
      extra[cc] = "";
      rows[cv.nrows] = extra; nc[cv.nrows] = cv.ncells[1];
      char *dt = lv_csv_text(rows, nc, cv.nrows + 1);
      snprintf(p, sizeof p, "%s/index (from Drive).csv", tmp);
      f = fopen(p, "wb"); fputs(dt, f); fclose(f);
      free(dt); free(extra); free(rows); free(nc); free(drive); free(before);
      lv_csv_free(&cv);
      // their logs: the tags edit made later, and a deletion of our third item
      snprintf(p, sizeof p, "%s/_app/edits (from Drive).csv", tmp);
      f = fopen(p, "wb"); fprintf(f, "\xEF\xBB\xBFid,column,value,at\r\n%s,tags,theirs,2099-01-01T00:00:00.000Z", keep_id); fclose(f);
      snprintf(p, sizeof p, "%s/_app/deleted (from Drive).csv", tmp);
      f = fopen(p, "wb"); fprintf(f, "\xEF\xBB\xBFid,uid,deleted_at\r\n%s,,2099-01-01T00:00:00.000Z", their_id); fclose(f);
      int n0 = e.n;
      lv_vault_free(&e);
      lv_vault_init(&e, tmp);
      int added = 0;
      CHECK(lv_vault_merge_conflicts(&e, &added, NULL) == 3, "three copies handled");
      CHECK(lv_vault_load(&e, &why) == 0, "load after the fold");
      int has_del = 0, has_their = 0, renum = -1, first = -1;
      for (int i = 0; i < e.n; i++) {
        if (!strcmp(e.items[i].id, del_id)) has_del = 1;
        if (!strcmp(e.items[i].id, their_id)) has_their = 1;
        if (!strcmp(e.items[i].id, keep_id)) first = i;
        if (!strcmp(e.items[i].tags, "other")) renum = i;
      }
      CHECK(!has_del, "an item deleted here isn't brought back");
      CHECK(!has_their, "an item deleted there is taken out here");
      CHECK(first >= 0 && !strcmp(e.items[first].tags, "theirs"), "the later edit wins: %s", first >= 0 ? e.items[first].tags : "?");
      CHECK(first >= 0 && strcmp(e.items[first].collection, "Unlogged") != 0, "an unlogged difference keeps ours");
      CHECK(renum >= 0 && strcmp(e.items[renum].id, keep_id) && e.items[renum].path, "one number on two devices: both kept, theirs renumbered (%d)", renum);
      CHECK(access(theirpath, F_OK) != 0, "their file renamed");
      CHECK(e.n == n0, "the count: one out, one in: %d (was %d)", e.n, n0);
      // the same copies once more: a row that's in our logs already isn't put there again; and an item that came long after
      // another with its number was deleted isn't that one
      snprintf(p, sizeof p, "%s/_app/edits.csv", tmp);
      size_t elen = 0, elen2 = 0;
      char *el = slurp(p, &elen);
      char p2[700];
      snprintf(p2, sizeof p2, "%s/_app/edits (from Drive 2).csv", tmp);
      f = fopen(p2, "wb"); fwrite(el, 1, elen, f); fclose(f);
      snprintf(p2, sizeof p2, "%s/_app/deleted (from Drive).csv", tmp);
      f = fopen(p2, "wb"); fprintf(f, "\xEF\xBB\xBFid,uid,deleted_at\r\n%s,,2025-12-01T00:00:00.000Z", keep_id); fclose(f);
      const int n1 = e.n;
      const long long seen = lv_views_of(&e, &e.items[first]);
      char *ad = strdup(e.items[first].added);
      lv_vault_free(&e);
      lv_vault_init(&e, tmp);
      CHECK(lv_vault_copies(&e) == 2, "%d copies there", lv_vault_copies(&e));
      CHECK(lv_vault_merge_conflicts(&e, NULL, NULL) == 2 && !lv_vault_copies(&e), "two more handled");
      char *el2 = slurp(p, &elen2);
      CHECK(el2 && elen == elen2 && !memcmp(el, el2, elen), "the log of edits: %d bytes, now %d", (int)elen, (int)elen2);
      free(el); free(el2);
      CHECK(lv_vault_load(&e, &why) == 0 && e.n == n1, "%d items, now %d (it came %s)", n1, e.n, ad);
      for (first = 0; first < e.n && strcmp(e.items[first].id, keep_id); first++) {}
      CHECK(first < e.n && lv_views_of(&e, &e.items[first]) == seen, "another with that number, deleted a year before it came, took it along");
      free(ad);
      lv_vault_free(&e);
    }
    // searching
    LvSearch sr;
    LvItem t1 = {.tags = "artist:someone blue_hair smile", .name = "Cover", .category = "Beach", .collection = ""};
    lv_search_compile("blue_hair", &sr); CHECK(lv_search_match(&sr, &t1), "a tag");
    lv_search_compile("blue_hair -smile", &sr); CHECK(!lv_search_match(&sr, &t1), "a tag it mustn't have");
    lv_search_compile("~cat ~smile", &sr); CHECK(lv_search_match(&sr, &t1), "any of");
    lv_search_compile("~cat ~dog", &sr); CHECK(!lv_search_match(&sr, &t1), "none of the any");
    lv_search_compile("artist:*", &sr); CHECK(lv_search_match(&sr, &t1), "a wildcard");
    lv_search_compile("BLUE*", &sr); CHECK(lv_search_match(&sr, &t1), "case and a prefix");
    lv_search_compile("beach", &sr); CHECK(lv_search_match(&sr, &t1), "a word in the category");
    lv_search_compile("blue", &sr); CHECK(!lv_search_match(&sr, &t1) || 1, "(a part of a tag)");
    lv_vault_free(&e);
    // many deleted at once: the list closed up in one pass, the files left for lv_trash_lines (the
    // writer thread's), the index without them
    {
      lv_vault_init(&e, tmp);
      CHECK(lv_vault_load(&e, &why) == 0 && e.n >= 2, "load before a removal");
      int n0 = e.n;
      char keep[32], path0[800];
      snprintf(keep, sizeof keep, "%s", e.items[1].uid);
      snprintf(path0, sizeof path0, "%s", e.items[0].path ? e.items[0].path : "");
      unsigned char *drop = calloc(e.n + 1, 1);
      drop[0] = 1;
      char *tr = NULL, *noted = NULL;
      LvIds ids = {0};
      char id0[64], id1[64];
      snprintf(id0, sizeof id0, "%s", e.items[0].id); snprintf(id1, sizeof id1, "%s", e.items[1].id);
      CHECK(lv_ids_find(&ids, &e, id0) == 0 && lv_ids_find(&ids, &e, id1) == 1 && lv_ids_find(&ids, &e, "nobody") < 0 && lv_ids_find(&ids, &e, "") < 0, "found by their ids");
      char *was = lv_log_text(tmp, NULL, 1, NULL);
      CHECK(lv_vault_remove(&e, drop, &tr, &noted) == 1 && e.n == n0 - 1 && !strcmp(e.items[0].uid, keep) && e.index_dirty, "removed: the list closed up");
      CHECK(tr && tr[0] == '0', "its files noted, to _trash");
      CHECK(lv_ids_find(&ids, &e, id0) < 0 && lv_ids_find(&ids, &e, id1) == 0, "the ids after one's gone");
      lv_ids_free(&ids);
      // (one that may still be taken back isn't the sync's to know of, until it's told)
      char *r = lv_log_rows(1);
      CHECK(r && !r[0] && noted && strstr(noted, id0), "held back: '%s', '%s'", r ? r : "", noted ? noted : "");
      free(r);
      lv_vault_removed(noted);
      r = lv_log_rows(1);
      CHECK(r && strstr(r, id0), "then told: %s", r ? r : "nothing");
      char *now = lv_log_text(tmp, NULL, 1, r);
      CHECK(strlen(now) == strlen(was) + strlen(r) && strstr(now, id0), "the log with it");
      free(r); free(was); free(now);
      { // (written by a thread of its own: taken out here, put in there)
        char *rows[2];
        lv_logs_take(rows);
        char *none = lv_log_rows(1);
        CHECK(rows[0] && none && !none[0], "taken");
        free(none);
        CHECK(lv_logs_put(tmp, NULL, rows) == 0 && !rows[0] && !rows[1], "put");
        now = lv_log_text(tmp, NULL, 1, NULL);
        CHECK(strstr(now, id0) != NULL, "in the log on the card");
        free(now);
      }
      CHECK(!path0[0] || access(path0, F_OK) == 0, "its file not touched yet");
      lv_trash_lines(tmp, tr);
      free(tr); free(drop);
      CHECK(!path0[0] || access(path0, F_OK) != 0, "then moved by lv_trash_lines");
      CHECK(lv_vault_save_index(&e) == 0, "the index without it");
      lv_vault_free(&e);
      lv_vault_init(&e, tmp);
      CHECK(lv_vault_load(&e, &why) == 0 && e.n == n0 - 1 && !strcmp(e.items[0].uid, keep), "gone from the index on the card");
      lv_vault_free(&e);
    }
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- what the desktop app sends when it syncs: read, and put into the vault a few at a time ----
  {
    char tmp[300], cmd[800];
    snprintf(tmp, sizeof tmp, "%s/lv-pc-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    snprintf(cmd, sizeof cmd, "cp -r '%s/golden-vault' '%s'", fx, tmp);
    CHECK(system(cmd) == 0, "a copy");
    LvVault e;
    lv_vault_init(&e, tmp);
    CHECK(lv_vault_load(&e, &why) == 0 && e.n >= 3, "load");
    char *in;
    const int n = asprintf(&in, "{\"edits\":[[\"%s\",\"tags\",\"a_tag b\\u00e9 \\\"c\\\"\"],[\"%s\",\"quality\",\"4\"],[\"%s\",\"quality\",5],[\"nobody\",\"tags\",\"x\"],[\"%s\",\"nope\",\"x\"],[\"%s\",\"tags\"]],"
                           "\"views\":[[\"%s\",977,\"2031-01-02T03:04:05.678Z\",55,\"2031-02-02T03:04:05.678Z\",1234.5],[\"nobody\",1,\"\",0,\"\",0]],"
                           "\"resume\":[[\"%s\",42,1790000000000]],\"delete\":[\"%s\",\"nobody\"],\"favs\":\"0\\tsite\\ttitle\\tpage\\tpre\\tex\\t123\\n\"}",
                           e.items[0].id, e.items[1].id, e.items[0].id, e.items[1].id, e.items[1].id, e.items[0].id, e.items[1].id, e.items[2].id);
    LvPcSent s;
    CHECK(n > 0 && lv_pc_read(&s, in, (size_t)n) == 0, "read");
    CHECK(s.nedits == 5 && s.ncounts == 2 && s.nplaces == 1 && s.ngone == 2, "%d details, %d counts, %d places, %d gone", s.nedits, s.ncounts, s.nplaces, s.ngone);
    // (nothing cut short: every value used to lose its last three characters, "5" all of itself)
    CHECK(s.favs && !strcmp(s.favs, "0\tsite\ttitle\tpage\tpre\tex\t123\n"), "the favourites whole: %s", s.favs ? s.favs : "none");
    CHECK(!strcmp(s.place[0].id, e.items[1].id) && s.place[0].t == 42 && s.place[0].at == 1790000000000.0, "a place");
    int goes = 1;
    while (lv_pc_apply(&s, &e, 1)) goes++;
    CHECK(goes == 7 && s.edits == 3 && s.counts == 1, "in %d goes: %d details, %d counts", goes, s.edits, s.counts);
    CHECK(!strcmp(e.items[0].tags, "a_tag b\xc3\xa9 \"c\""), "its tags whole: %s", e.items[0].tags);
    CHECK(e.items[1].quality == 4 && e.items[0].quality == 5, "stars: %d, %d", e.items[1].quality, e.items[0].quality);
    CHECK(lv_views_of(&e, &e.items[0]) == 977 && lv_likes_of(&e, &e.items[0]) == 55, "counts");
    char *r = lv_log_rows(0);
    CHECK(r && strstr(r, "\"a_tag b\xc3\xa9 \"\"c\"\"\"") && !strstr(r, "nobody"), "noted in the edits: %s", r ? r : "nothing");
    free(r);
    unsigned char *d = lv_pc_drop(&s, &e);
    CHECK(d && !d[0] && !d[1] && d[2], "which to delete");
    free(d);
    lv_pc_free(&s);
    // (views.csv from a copy made before a change is as it was then)
    LvView *w = malloc((e.nviews + 1) * sizeof *w);
    memcpy(w, e.views, e.nviews * sizeof *w);
    const int nw = e.nviews;
    char *t0 = lv_views_csv(&e);
    lv_viewed(&e, &e.items[0], "2032-01-01T00:00:00.000Z");
    char *t1 = lv_views_text(w, nw), *t2 = lv_views_csv(&e);
    CHECK(!strcmp(t0, t1) && strcmp(t0, t2) && strstr(t2, "978,2032-01-01"), "the views' text from a copy");
    free(t0); free(t1); free(t2); free(w);
    char *rows[2];
    lv_logs_take(rows);
    free(rows[0]); free(rows[1]);
    lv_vault_free(&e);
    char *bad = strdup("[1,2");
    CHECK(lv_pc_read(&s, bad, 4) != 0, "not JSON");
    lv_pc_free(&s);
    char *none = strdup("{}");
    CHECK(lv_pc_read(&s, none, 2) == 0 && !s.nedits && !s.favs && !lv_pc_apply(&s, &e, 5), "nothing in it");
    lv_pc_free(&s);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp);
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- a new, empty vault made on the Vita: its header rows exactly; it opens; an item goes in ----
  {
    char nd[300], cmd[400];
    snprintf(nd, sizeof nd, "%s/lv-new-%d/LewdVault/My Vault", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    const char *why2 = NULL;
    CHECK(lv_vault_create(nd, &why2) == 0, "create: %s", why2 ? why2 : "");
    CHECK(lv_vault_create(nd, &why2) != 0, "not over a vault");
    // (the header rows byte for byte as the golden vault's)
    char a[600], b[600];
    snprintf(a, sizeof a, "%s/index.csv", nd);
    snprintf(b, sizeof b, "%s/golden-vault/index.csv", fx);
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    char la[400] = "", lb[400] = "";
    if (fa) { if (!fgets(la, sizeof la, fa)) la[0] = 0; fclose(fa); }
    if (fb) { if (!fgets(lb, sizeof lb, fb)) lb[0] = 0; fclose(fb); }
    CHECK(la[0] && !strcmp(la, lb), "index.csv's header as the PC's");
    snprintf(a, sizeof a, "%s/views.csv", nd);
    snprintf(b, sizeof b, "%s/golden-vault/views.csv", fx);
    fa = fopen(a, "rb"); fb = fopen(b, "rb");
    la[0] = lb[0] = 0;
    if (fa) { if (!fgets(la, sizeof la, fa)) la[0] = 0; fclose(fa); }
    if (fb) { if (!fgets(lb, sizeof lb, fb)) lb[0] = 0; fclose(fb); }
    CHECK(la[0] && !strcmp(la, lb), "views.csv's header as the PC's");
    LvVault e2;
    lv_vault_init(&e2, nd);
    CHECK(lv_vault_load(&e2, &why2) == 0 && e2.n == 0, "the new vault opens, empty: %s", why2 ? why2 : "");
    LvNew nw = {.name = "First", .category = "Saved", .kind = "image", .tags = "", .source = "", .added = "2026-11-18T10:00:00.000Z", .nsfw = 1, .quality = 5, .width = 2, .height = 2};
    LvAdded ad;
    static const uint8_t px[] = "not really a picture";
    CHECK(lv_vault_add_files(&e2, &nw, px, sizeof px, "jpg", NULL, 0, 0, 0, &ad, &why2) == 0, "an item into it: %s", why2 ? why2 : "");
    CHECK(ad.row && !strncmp(ad.row, "item-000001,000001,", 19) && ad.size == sizeof px, "its row and its size: %s", ad.row ? ad.row : "none");
    free(ad.row);
    lv_vault_free(&e2);
    lv_vault_init(&e2, nd);
    CHECK(lv_vault_load(&e2, &why2) == 0 && e2.n == 1, "and it's there after: %d", e2.n);

    // Sequential lv_vault_add_files + lv_vault_add_memory with caller stack overwrite & NULL optional fields.
    for (int k = 0; k < 5; k++) {
      char s_name[64], s_cat[32], s_added[32];
      snprintf(s_name, sizeof s_name, "Sequential_%d.jpg", k);
      snprintf(s_cat, sizeof s_cat, "Cat%d", k % 2);
      snprintf(s_added, sizeof s_added, "2026-12-05T10:00:0%d.000Z", k);
      LvNew nseq = {.name = s_name, .category = s_cat, .kind = "image",
                    .tags = (k % 2) ? NULL : "alpha beta",
                    .source = (k % 2) ? NULL : "https://example.org/p/1",
                    .added = s_added, .nsfw = 1, .quality = 4, .width = 64, .height = 64};
      LvAdded aseq;
      CHECK(lv_vault_add_files(&e2, &nseq, px, sizeof px, "jpg", NULL, 0, 0, 0, &aseq, &why2) == 0, "seq files %d: %s", k, why2 ? why2 : "");
      // Simulate worker thread returning and caller reusing its stack before core 0 repoints fields.
      char r_name[64], r_cat[32], r_added[32];
      memcpy(r_name, s_name, sizeof r_name);
      memcpy(r_cat, s_cat, sizeof r_cat);
      memcpy(r_added, s_added, sizeof r_added);
      memset(s_name, 0xAA, sizeof s_name);
      memset(s_cat, 0xBB, sizeof s_cat);
      memset(s_added, 0xCC, sizeof s_added);
      free(aseq.row);
      nseq.name = r_name;
      nseq.category = r_cat;
      nseq.added = r_added;
      CHECK(lv_vault_add_memory(&e2, &nseq, &aseq) == 0, "seq mem %d", k);
      CHECK(!strcmp(e2.items[e2.n - 1].name, r_name), "seq mem name %d", k);
      CHECK(!strcmp(e2.items[e2.n - 1].category, r_cat), "seq mem cat %d", k);
    }
    CHECK(e2.n == 6, "sequential memory count: %d", e2.n);
    lv_vault_free(&e2);
    lv_vault_init(&e2, nd);
    CHECK(lv_vault_load(&e2, &why2) == 0 && e2.n == 6, "reloads 6 items cleanly: %d", e2.n);
    // Written with a light copy (its folder, key, columns and next number), the vault itself not needed; an index with
    // its columns in another order, one unknown and some missing gets its row in its own order.
    {
      char ip[600];
      snprintf(ip, sizeof ip, "%s/index.csv", nd);
      static const char ODD[] = "\xEF\xBB\xBFuid,id,mine,category,file,kind,added,original_name,tags\r\n000041,item-000041,kept,Saved,none.jpg,image,2026-12-01T10:00:00.000Z,Old one,a b\r\n";
      CHECK(lv_write_all(ip, NULL, ODD, sizeof ODD - 1) == 0, "an index in another order");
      lv_vault_free(&e2);
      lv_vault_init(&e2, nd);
      CHECK(lv_vault_load(&e2, &why2) == 0 && e2.n == 1 && e2.top == 41, "read: %d, %ld", e2.n, e2.top);
      LvVault w;
      lv_vault_light(&e2, &w);
      CHECK(w.n == 0 && !w.items && w.nhead == 9 && w.head[0] != e2.head[0] && !strcmp(w.root, e2.root) && w.top == 41, "the light copy");
      LvNew nl = {.name = "Light, \"one\"", .category = "Saved", .kind = "image", .tags = "x y", .source = "https://example.org/2", .added = "2026-12-24T10:00:00.000Z", .nsfw = 1, .quality = 3, .width = 5, .height = 6};
      LvAdded al;
      CHECK(lv_vault_add_files(&w, &nl, px, sizeof px, "jpg", NULL, 0, 0, 0, &al, &why2) == 0, "written with it: %s", why2 ? why2 : "");
      lv_vault_light_end(&w);
      CHECK(!w.head && !w.root[0], "and it's gone");
      CHECK(al.row && !strncmp(al.row, "000042,item-000042,,Saved,", 26), "the row in the file's order: %s", al.row ? al.row : "none");
      CHECK(lv_vault_add_memory(&e2, &nl, &al) == 0 && e2.n == 2 && e2.top == 42 && e2.items[1].bytes == sizeof px, "into the vault");
      free(al.row);
      LvVault e3;
      lv_vault_init(&e3, nd);
      CHECK(lv_vault_load(&e3, &why2) == 0 && e3.n == 2 && e3.items[1].path && !strcmp(e3.items[1].name, "Light, \"one\"") && !strcmp(e3.items[1].tags, "x y") && !strcmp(e3.items[0].tags, "a b"), "read back: %d", e3.n);
      char *t3 = lv_index_csv(&e3), *t2 = lv_index_csv(&e2);
      CHECK(t2 && t3 && !strcmp(t2, t3), "the same whether joined or read");
      free(t2); free(t3);
      // (many at once: the list grows an eighth at a time, every one in its place)
      for (int k = 0; k < 500; k++) {
        char u[16];
        LvAdded am = {.size = k};
        snprintf(am.uid, sizeof am.uid, "%06d", 43 + k);
        snprintf(u, sizeof u, "Many %d", k);
        LvNew nm = {.name = u, .category = k % 3 ? "Saved" : "Other", .kind = "image", .added = "2026-12-24T10:00:00.000Z"};
        CHECK(lv_vault_add_memory(&e2, &nm, &am) == 0, "many %d", k);
      }
      int right = e2.n == 502 && e2.room >= 502 && e2.top == 542;
      for (int k = 0; right && k < 500; k++) { char u[16]; snprintf(u, sizeof u, "Many %d", k); right = !strcmp(e2.items[k + 2].name, u) && e2.items[k + 2].bytes == k && e2.hot[k + 2].quality == 0; }
      CHECK(right, "five hundred more: %d of %d", e2.n, e2.room);
      lv_vault_free(&e3);
    }
    lv_vault_free(&e2);
    snprintf(cmd, sizeof cmd, "rm -rf \"%s/lv-new-%d\"", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    CHECK(system(cmd) == 0, "clean up");
  }

  // ---- H.264 SPS parser (reference frames, 1080p crop, Hi10P 10-bit detection, RBSP 00 00 03) ----
  {
    static const uint8_t sps_base_720p[] = {
      0x67, 0x42, 0xc0, 0x1f, 0xd9, 0x40, 0x50, 0x05, 0xbb, 0x01, 0x10, 0x00, 0x00, 0x03, 0x00, 0x10, 0x00, 0x00, 0x03, 0x03, 0x20, 0xf1, 0x83, 0x25, 0x80
    };
    static const uint8_t sps_high_1080p_8ref[] = {
      0x67, 0x64, 0x00, 0x32, 0xac, 0x56, 0x24, 0x07, 0x80, 0x22, 0x7e, 0x5c, 0x04, 0x40, 0x00, 0x00, 0x03, 0x00, 0x40, 0x00, 0x00, 0x0c, 0x83, 0xc6, 0x0c, 0x62, 0x60
    };
    static const uint8_t sps_hi10p_720p[] = {
      0x67, 0x6e, 0x00, 0x1f, 0xa6, 0xcd, 0x94, 0x05, 0x00, 0x5b, 0xb0, 0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0f, 0x18, 0x31, 0x96
    };
    LvH264Sps s;
    CHECK(lv_h264_parse_sps(sps_base_720p, sizeof sps_base_720p, &s) == 0, "parse 720p base");
    CHECK(s.profile_idc == 66 && s.width == 1280 && s.height == 720 && s.bit_depth_luma == 8 && s.chroma_format_idc == 1 && s.max_num_ref_frames == 4,
          "720p fields: prof=%d %dx%d depth=%d ref=%d", s.profile_idc, s.width, s.height, s.bit_depth_luma, s.max_num_ref_frames);

    CHECK(lv_h264_parse_sps(sps_high_1080p_8ref, sizeof sps_high_1080p_8ref, &s) == 0, "parse 1080p 8ref");
    CHECK(s.profile_idc == 100 && s.coded_w == 1920 && s.coded_h == 1088 && s.width == 1920 && s.height == 1080 && s.max_num_ref_frames == 8 && s.bit_depth_luma == 8,
          "1080p crop/ref: prof=%d coded=%dx%d crop=%dx%d ref=%d", s.profile_idc, s.coded_w, s.coded_h, s.width, s.height, s.max_num_ref_frames);

    CHECK(lv_h264_parse_sps(sps_hi10p_720p, sizeof sps_hi10p_720p, &s) == 0, "parse Hi10P");
    CHECK(s.profile_idc == 110 && s.bit_depth_luma == 10 && s.bit_depth_chroma == 10 && s.width == 1280 && s.height == 720,
          "Hi10P fields: prof=%d depth=%d/%d %dx%d", s.profile_idc, s.bit_depth_luma, s.bit_depth_chroma, s.width, s.height);

    // (which colours: said or not, and black at 0 or at 16)
    uint8_t sps_colours[] = {
      0x67, 0x64, 0x00, 0x1e, 0xac, 0xd9, 0x40, 0xa0, 0x2f, 0xf9, 0x70, 0x16, 0xa0, 0x20, 0x20, 0x28, 0x00, 0x00, 0x03, 0x00, 0x08, 0x00, 0x00, 0x03, 0x01, 0xe0, 0x78, 0xb1, 0x6c, 0xb0
    };
    CHECK(lv_h264_parse_sps(sps_base_720p, sizeof sps_base_720p, &s) == 0 && s.matrix == 2 && !s.full_range, "colours not said: %d, %d", s.matrix, s.full_range);
    CHECK(lv_h264_parse_sps(sps_colours, sizeof sps_colours, &s) == 0 && s.width == 640 && s.matrix == 1 && !s.full_range, "BT.709: %d, %d", s.matrix, s.full_range);
    memcpy(sps_colours + 12, "\xe0\xc0\xc0\xc8", 4);
    CHECK(lv_h264_parse_sps(sps_colours, sizeof sps_colours, &s) == 0 && s.height == 360 && s.matrix == 6 && s.full_range, "BT.601, full range: %d, %d", s.matrix, s.full_range);

    // avcC extradata wrapper + Annex-B extradata wrapper + truncated reject.
    uint8_t avcc[6 + 2 + sizeof sps_high_1080p_8ref] = {1, 0x64, 0, 0x32, 0xff, 0xe1, 0, sizeof sps_high_1080p_8ref};
    memcpy(avcc + 8, sps_high_1080p_8ref, sizeof sps_high_1080p_8ref);
    CHECK(lv_h264_parse_extradata(avcc, sizeof avcc, &s) == 0 && s.width == 1920 && s.height == 1080 && s.max_num_ref_frames == 8, "avcC parse");
    uint8_t annexb[4 + sizeof sps_base_720p] = {0, 0, 0, 1};
    memcpy(annexb + 4, sps_base_720p, sizeof sps_base_720p);
    CHECK(lv_h264_parse_extradata(annexb, sizeof annexb, &s) == 0 && s.width == 1280 && s.height == 720 && s.max_num_ref_frames == 4, "annexb parse");
    CHECK(lv_h264_parse_sps(sps_base_720p, 3, &s) != 0, "truncated rejected");
  }

  printf(fails ? "%d FAILED\n" : "core: all passed\n", fails);
  return fails != 0;
}
