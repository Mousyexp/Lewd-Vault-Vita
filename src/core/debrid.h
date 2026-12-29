// TorBox, Real-Debrid, AllDebrid, Premiumize and Debrid-Link: a torrent as a file that plays over https, by the account of whoever uses the app (their
// key, typed in on the Vita or sent from the phone page; there's none in the app). The torrents themselves are found
// by the "Debrid" site (booru.c, BK_DEBRID); nothing is ever exchanged with other people's computers from here.
#pragma once
#include <stddef.h>
#include "net.h"

enum { DB_NONE, DB_TORBOX, DB_REAL, DB_ALL, DB_PREMIUM, DB_LINK, DB_N };
// A key is kept, and handed to everything here, with its service before it: "ad:<key>" (without: an older version's, told by its shape)
int lv_debrid_svc(const char *key); // (DB_NONE: it's nobody's)
int lv_debrid_fits(int svc, const char *key); // (1: the key alone, without that, could be one of its)
const char *lv_debrid_tag(int svc), *lv_debrid_name(int svc), *lv_debrid_where(int svc); // ("ad"; "AllDebrid"; where on its site the key is)
int lv_debrid_tells(int svc); // (1: it can say which torrents it has ready)
// (this many days left till then, as the Vita's clock has it; 0: today or over)
int lv_debrid_days(long long until, long long now);
// Whether the account of that key can be used: asked of the service. 0, and what it said in *a; -1: it couldn't be asked (*err)
enum { DA_GOOD = 1, DA_REFUSED, DA_UNPAID }; // (the key's not taken; it's an account without a paid plan)
typedef struct { int state; char plan[24]; long long until; } LvDebridAcct; // (plan, until: "" and 0 where it doesn't say)
int lv_debrid_account(LvHttp *h, const char *key, LvDebridAcct *a, volatile int *cancel, const char **err);
// A file of the service's own to measure its speed with: nothing of it goes into anyone's account, and no key is sent. 0; -1: none
int lv_debrid_sample(LvHttp *h, int svc, char *url, size_t cap, volatile int *cancel, const char **err);
// Which of the torrents (hashes of 40 letters) the service has ready: 1 in has[] for each. -1: it doesn't say
int lv_debrid_ready(LvHttp *h, const char *key, const char (*hash)[41], int n, signed char *has, volatile int *cancel);
// The address of the video a BK_DEBRID post's page stands for ("...view/<n>#<hash>/<episode>/<name>"). 0; -1: why in *err
// (the service may still be fetching it); -2: it's not to be shown.
// w (may be NULL): how long to wait for a torrent the service hasn't got yet, in seconds (it's given up sooner when it gets no
// further for STILL s, unless somebody's looking on: patient; then an answer that didn't come is asked for again too)
// only: just what it has ready is wanted. It isn't waited for otherwise, nor left in the account
// And, for the screen, how far it is: 0, or one of DW_...; percent there; and what's -1 where nobody says: kbs KB a second,
// seeds how many share it, left seconds till it's all there. still: seconds it has got no further, lost: it can't be asked just now
enum { DW_ASK = 1, DW_FIND, DW_QUEUE, DW_FETCH, DW_MOVE, DW_OPEN }; // (asked for; who shares it is looked for; others are before it; on its way; put in its place; there)
typedef struct { int most, only, patient; volatile int stage, percent, kbs, seeds, left, still, lost; } LvDebridWait;
int lv_debrid_link(LvHttp *h, const char *key, const char *page, char *url, size_t cap, LvDebridWait *w, volatile int *cancel, const char **err);
// Of a torrent's files, the one with that episode (0: not said which), or -1. Extras aren't taken
int lv_debrid_pick(const char *const *name, const double *size, int n, int ep);
