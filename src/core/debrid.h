// TorBox and Real-Debrid: a torrent as a file that plays over https, by the account of whoever uses the app (their
// key, typed in on the Vita or sent from the phone page; there's none in the app). The torrents themselves are found
// by the "Debrid" site (booru.c, BK_DEBRID); nothing is ever exchanged with other people's computers from here.
#pragma once
#include <stddef.h>
#include "net.h"

enum { DB_NONE, DB_TORBOX, DB_REAL };
int lv_debrid_svc(const char *key); // (told by the key's shape; DB_NONE: it's neither's)
const char *lv_debrid_name(int svc);
// Which of the torrents (hashes of 40 letters) TorBox has ready: 1 in has[] for each. Real-Debrid doesn't say (-1)
// (this many days left till then, as the Vita's clock has it; 0: today or over)
int lv_debrid_days(long long until, long long now);
// Whether the account of that key can be used: asked of the service. 0, and what it said in *a; -1: it couldn't be asked (*err)
enum { DA_GOOD = 1, DA_REFUSED, DA_UNPAID }; // (the key's not taken; it's an account without a paid plan)
typedef struct { int state; char plan[24]; long long until; } LvDebridAcct; // (plan, until: "" and 0 where it doesn't say)
int lv_debrid_account(LvHttp *h, const char *key, LvDebridAcct *a, volatile int *cancel, const char **err);
// A file of the service's own to measure its speed with: nothing of it goes into anyone's account, and no key is sent. 0; -1: none
int lv_debrid_sample(LvHttp *h, int svc, char *url, size_t cap, volatile int *cancel, const char **err);
int lv_debrid_ready(LvHttp *h, const char *key, const char (*hash)[41], int n, signed char *has, volatile int *cancel);
// The address of the video a BK_DEBRID post's page stands for ("...view/<n>#<hash>/<episode>/<name>"). 0; -1: why in *err
// (the service may still be fetching it); -2: it's not to be shown.
// w (may be NULL): how long to wait for a torrent the service hasn't got yet, in seconds (it's given up sooner when it gets no
// further for STILL s); and, for the screen, that it's being fetched and how much of it is there
typedef struct { int most; volatile int fetching, percent; } LvDebridWait;
int lv_debrid_link(LvHttp *h, const char *key, const char *page, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err);
// Of a torrent's files, the one with that episode (0: not said which), or -1. Extras aren't taken
int lv_debrid_pick(const char *const *name, const double *size, int n, int ep);
