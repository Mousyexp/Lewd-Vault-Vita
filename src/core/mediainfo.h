#pragma once
#include <stddef.h>
// A video's length in seconds from its header (MP4/M4V/MOV: the movie header; WebM/MKV: the segment's
// info), without decoding it. 0 when it isn't said or the file can't be read.
double lv_media_duration(const char *path);
// The same from bytes already read (the file's start, or all of it); size: the file's whole size.
double lv_media_duration_mem(const unsigned char *b, size_t n);
