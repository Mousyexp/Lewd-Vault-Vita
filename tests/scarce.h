// Put in front of the vault's core by tests/run.sh (-include) to build scarce_test.c: every call it makes for memory or
// to the card goes through that test, which lets one fail, or all of them from one on.
#pragma once
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void *s_malloc(size_t n);
void *s_calloc(size_t a, size_t b);
void *s_realloc(void *p, size_t n);
char *s_strdup(const char *s);
FILE *s_fopen(const char *path, const char *mode);
size_t s_fread(void *b, size_t size, size_t n, FILE *f);
size_t s_fwrite(const void *b, size_t size, size_t n, FILE *f);
int s_fflush(FILE *f);
int s_fclose(FILE *f);
int s_rename(const char *a, const char *b);
int s_remove(const char *path);
int s_mkdir(const char *path, mode_t mode);
int s_rmdir(const char *path);
int s_truncate(const char *path, off_t n);
int s_stat(const char *path, struct stat *st);
DIR *s_opendir(const char *path);
struct dirent *s_readdir(DIR *d);

#undef strdup
#define malloc s_malloc
#define calloc s_calloc
#define realloc s_realloc
#define strdup s_strdup
#define fopen s_fopen
#define fread s_fread
#define fwrite s_fwrite
#define fflush s_fflush
#define fclose s_fclose
#define rename s_rename
#define remove s_remove
#define mkdir s_mkdir
#define rmdir s_rmdir
#define truncate s_truncate
#define stat(path, st) s_stat(path, st) // (the call only: struct stat stays)
#define opendir s_opendir
#define readdir s_readdir
