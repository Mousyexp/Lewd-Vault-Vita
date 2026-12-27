// What the three parts of the Google Drive sync share (the app's side of it is drive.h): drive.c, the account and the
// calls to Google; drive_files.c, Drive's files, up, down and by their ids; drive_sync.c, a vault kept in step.
#pragma once
#include "drive.h"
#include "json.h"
#include "md5.h"
#include "net.h"
#include <stddef.h>
#include <stdint.h>

#define DIRP "ux0:data/LWDV00001/drive"
#define FOLDER_MIME "application/vnd.google-apps.folder"
#define SIGNED_OUT "Google signed you out: sign in again"
#define SIGNED_OUT_WEEK "Google signs out a project in “Testing” after a week. Set yours to “In production” (Audience), then sign in again"
#define FULL "Your Google Drive is full"
#define NOT_ON "The Google Drive API isn't turned on in your Google Cloud project"
#define NO_KEY "Google doesn't know this key any more: put it in again"
#define NOT_KEPT "Drive didn't keep the file"
#define NO_MEM "Not enough memory"
#ifndef CHUNK // (its test has smaller ones)
#define CHUNK (8u * 1024 * 1024) // (a multiple of 256 KB, as resumable uploads want)
#define SMALL (4u << 20)         // (a file up to this big goes in one request, several of them at once)
#endif
#ifndef LOG
#ifdef LV_DEBUG
// (app/base.c's log queue: written by a thread of its own, never waiting here for the memory card)
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif
#endif

// ---- drive.c ----
extern char drv_files[200], drv_upload[200]; // (Google's addresses)
extern LvHttp *drv_http;
extern volatile int drv_cancel;
extern int drv_patience; // (ms: how much longer this job puts up with no Wi-Fi, or with a Google that's too busy)
void drv_patient(int ms); // (that, and as much as it comes back to with what goes through)
void drv_now_is(int state);
uint64_t drv_now(void);  // (us)
void drv_rest(int ms);
void drv_text(char *to, size_t cap, const char *f, ...); // (drive.message and drive.file, which the screen's thread reads)
#define drv_say(...) drv_text(drive.message, sizeof drive.message, __VA_ARGS__)
#define drv_file_is(path) drv_text(drive.file, sizeof drive.file, "%s", path)
void drv_failed(const char *path, const char *why); // (drive.failed, and what drive_fails tells)
void drv_first_failed(char why[100]);
void drv_put_over(const char *part, const char *to);  // (one written whole beside a file takes its place)
void drv_put_mend(const char *part, const char *to);  // (before it's read: where the power went in between)
void drv_url_enc(const char *v, char *o, size_t cap);
void drv_json_esc(const char *s, char *o, size_t cap);
int drv_refresh(const char **why); // a token that's good. 0, or -1
#define AUTH 2200
LvReq drv_signed(const LvReq *rq, const char **hs, char *auth); // (rq with the token and the app's name among its headers; hs: room for 8, auth: AUTH, for the token's line)
void drv_token_over(void);
int drv_too_fast(int st, const uint8_t *b); // (what Google answered, and why it turned something down)
int drv_is_full(int st, const uint8_t *b);
int drv_passing(int st, const uint8_t *b);  // (it may be over in a while)
void drv_answered(int st, const uint8_t *b, const char **why); // (every last answer, to those who don't ask by drv_call)
// After one that went wrong: 1, it's to be asked again, and the time for it has come; 0: it isn't, or the patience is used up.
// With no Wi-Fi at all that's waited for, which doesn't count as a try
int drv_wait(int st, const uint8_t *b, int *tries);
int drv_call(const char *url, const LvReq *rq, uint8_t **out, size_t *n, const char **why); // the status, <0: no answer
int drv_call_json(const char *url, const LvReq *rq, Json *j, uint8_t **raw, const char **why); // 0; -1; or -the status
int drv_favs_work(const char **why); // (the favourites, after a vault's sync; drv_favs_after: how it went)
void drv_favs_after(int r, const char *why);
void drv_synced_at(void); // (now: drive_last_sync)
void drv_clock(char at[20]); // (now, as "YYYY-MM-DD HH:MM")
void drv_folders_load(void);

// ---- drive_files.c ----
// One of them as Drive tells of it (big: not many of them at a time)
typedef struct { char id[80], name[800], parent[80], mime[80], md5[40]; int64_t size; int trashed; } DrvFile;
int drv_list(const char *q, int (*each)(void *u, const DrvFile *f), void *u, const char **why); // every one that this asks for (NULL: all). each: 0, or that's enough. 0, or -1
int drv_about(const char *id, DrvFile *f, const char **why); // 0; 1: it's gone; -1
void drv_ids_want(int n);              // (how many new ones there'll be use for)
int drv_new_id(char *out, size_t cap); // given out by Drive beforehand: what's asked for again as no answer came is still made only once. 0, or -1: there's none
void drv_ids_over(void);
int drv_root(const char *folder, char id[80], int make, const char **why); // The folder of that name in My Drive (id: as it was, "" not known). 0; 1: it isn't there; -1
int drv_make_folder(const char *name, const char *parent, char *id_out, size_t cap, const char **why);
int drv_child(const char *parent, const char *name, char *id, size_t cap, const char **why); // (id: "" there's none)
int drv_move(const char *id, const char *name, const char *from, const char *to, const char **why); // (from, to: folders; the same one: only its name)
int drv_trash(const char *id, const char **why);
// The md5 of a file's bytes as they go by (LvReq.tap): of what was sent or came, without reading it again
typedef struct { LvMd5 m; int bad; } DrvTap;
void drv_tap(void *u, uint64_t at, const uint8_t *b, size_t n);
int drv_tap_says(const DrvTap *t, uint64_t all, const char *path, char hex[33]); // (path: read, if they didn't all go by. 0, or -1)
// A small file up in one request: into a folder, by an id given out before, or over one that's there
typedef struct { LvReq rq; const char *hs[2]; char url[400], type[96], id[80], head[1100], tail[32]; DrvTap tap; } DrvPut;
void drv_put_make(DrvPut *p, const char *path, uint64_t size, const char *name, const char *parent, const char *id, int there);
int drv_put_took(const DrvPut *p, int st, const uint8_t *b, size_t n, char id_out[80], char md5_out[33], const char **why); // (what Drive answered to it: 0, or -1)
// A file up, whatever its size. A big one goes on where it broke off, by the session that was noted. Checked: what's there is what's here
typedef struct {
  const char *path, *name, *parent;
  char id[80]; int there;            // (there: it's to go over this one; else it's new, and gets this id)
  int64_t size;                      // (as it is on the card now)
  char session[1500];                // ("": none)
  void (*noted)(void *u, const char *session); void *u; // (NULL: nobody wants to know)
  char md5[33];                      // (as it's there after)
} DrvUp;
int drv_up(DrvUp *u, const char **why); // 0, or -1
// A file down into `to`, what's there of it gone on from. Checked: it's what Drive says it has (md5: "" not known; as it came, after)
int drv_down(const char *id, const char *to, int64_t size, char md5[33], const char **why); // 0; 1: it's gone there; -1

// ---- drive_sync.c ----
void drv_sync(void); // (all of it, on the thread that's for it)
extern int drv_sync_flags, drv_sync_has_key;
extern char drv_sync_root[600], drv_sync_folder[80];
extern uint8_t drv_sync_key[32];
