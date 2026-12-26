// MD5 (RFC 1321): what Google Drive says of each of its files, to tell whether it's the same one as here.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t a, b, c, d; uint64_t n; uint8_t buf[64]; } LvMd5;
void lv_md5_init(LvMd5 *m);
void lv_md5_add(LvMd5 *m, const void *data, size_t n);
void lv_md5_end(const LvMd5 *m, char hex[33]); // (m stays as it is: more may be added to it after)
int lv_md5_file(const char *path, char hex[33], volatile int *cancel); // 0, or -1: it can't be read to its end, or it was stopped
