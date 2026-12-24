// Untraceable vaults on the Vita: the same format as src-tauri/src/crypt.rs, written again in C.
// A file is "LVX1", a 12-byte nonce, then the bytes XORed with ChaCha20 (RFC 8439, counter from 0).
// The key is PBKDF2-HMAC-SHA256(password, "lewd-vault/untraceable/v1", 310000). A plain file (no
// "LVX1") reads as it is. Portable C: tests/core_test.c checks it against the golden vaults.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

void lv_sha256(const uint8_t *data, size_t n, uint8_t out[32]);
void lv_derive(const char *password, uint8_t key[32]);
void lv_chacha20_xor(const uint8_t key[32], const uint8_t nonce[12], uint64_t pos, uint8_t *restrict buf, size_t n);
int lv_check_ok(const uint8_t key[32], const uint8_t *bytes, size_t n);
void lv_random(uint8_t *out, size_t n);

// A file opened for reading: decrypted as read, any byte range (videos seek, thumbnails are slices).
typedef struct {
  FILE *f;
  int enc;
  uint8_t key[32], nonce[12];
  uint64_t len; // the plain length
} LvFile;

// key: NULL for a normal vault. 0 on success.
int lv_open(LvFile *lf, const char *path, const uint8_t *key);
// The same, for reading in big pieces (32 KB and up): no buffer between, each lv_read_at one read of
// the file straight into buf. (The C library's buffer is 1 KB on the Vita: a big read went to the
// memory card a kilobyte at a time.) Many small reads are slower this way.
int lv_open_direct(LvFile *lf, const char *path, const uint8_t *key);
size_t lv_read_at(LvFile *lf, uint64_t off, void *buf, size_t n);
void lv_close(LvFile *lf);
// The whole file, decrypted (malloc'd, NUL-terminated; *n without the NUL). NULL if it can't.
uint8_t *lv_read_all(const char *path, const uint8_t *key, size_t *n);
// The same, told why it can't: *lost is 1 for a file that's there and couldn't be read, or not whole (the card failing, no memory
// for it), 0 for one that isn't there. The first must never be taken for the second, and written anew without what's in it.
uint8_t *lv_read_there(const char *path, const uint8_t *key, size_t *n, int *lost);
// Adds to the end of a file (one of ours stays encrypted: the keystream goes on from where it
// ended). 0 on success; else the file's as it was.
int lv_append(const char *path, const uint8_t *key, const void *data, size_t n);
// A file copied (encrypted when key is set), in pieces, next to `to` then moved over it. 0 on success.
int lv_copy_file(const char *from, const char *to, const uint8_t *key);
// (the same of what someone has: the next up to n bytes of it, from `at` on, into b. How many; 0: that was
//  all; below 0: it can't be had)
typedef long (*LvTell)(void *u, uint64_t at, uint8_t *b, size_t n);
int lv_copy_told(LvTell tell, void *u, const char *to, const uint8_t *key);
// A FILE read or written in big pieces (4 KB and up), each straight between the caller's memory and the
// card: as lv_open_direct, for what isn't the vault's own.
FILE *lv_fopen_big(const char *path, const char *mode);
// Called after each piece of a big file that a background job has read or copied, n bytes: the app has it
// rest there while a video plays from the same card. NULL: it goes straight on.
extern void (*lv_file_rest)(size_t n);
// Written next to it, then moved over it; encrypted with a fresh nonce when key is set. 0 on success.
// A write of lv_write_all's that was cut short (the battery, a crash), or a Drive sync's: undone, so that the file is
// there as it was
void lv_write_mend(const char *path);
int lv_write_all(const char *path, const uint8_t *key, const void *data, size_t n);
