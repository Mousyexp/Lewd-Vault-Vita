// Google Drive on the Vita: the vault kept in step with the PC's "Lewd Vault" folder in Drive, the
// way src-tauri/src/gdrive.rs does it (the same folders, the same rules), signed in with a QR code.
#pragma once
#include "lists_card.h"
#include <stdint.h>

enum { DRV_IDLE, DRV_CODE, DRV_SYNCING, DRV_DONE, DRV_FAILED };
typedef struct {
  volatile int state;
  int signing; // (1: signing in, 0: a sync)
  // signing in: the code to type at the address (the QR code takes the phone there)
  char user_code[32], url[128];
  volatile uint64_t code_until; // (sceKernelGetProcessTimeWide: when the code runs out)
  // a sync: how far, and what it did
  volatile int total, done, up, down, here, there, conflicts, failed;
  volatile int64_t bytes_left; // (downloads still to come)
  // the big file on its way: frac of n bytes, after the at that are there already, of all in all (0: none)
  volatile float frac;
  volatile int64_t at, n, all;
  int got[3], gave[3];          // (once it's over, of the vault's items: new, changed, deleted, here and in Drive)
  int quiet, idle;              // (it came by itself; and there was nothing for it to do: 1 nothing new, 2 this vault isn't one that's synced)
  int ask;                      // (it stopped: is that meant? More than half would go, 1: from this Vita, 2: from Drive; 3: that folder goes with another vault. DRIVE_SURE: go on)
  char message[300], file[200]; // (the file now. Another thread's while it works: the screen has them from drive_said)
} DriveStatus;
extern DriveStatus drive;
// (the first few that didn't go through, and why. How many are in f, -1: they're being written this very moment)
#define DRIVE_FAILS 6
typedef struct { char path[120], why[100]; } DriveFail;
int drive_fails(DriveFail f[DRIVE_FAILS]);
// Those two, copied (NULL: not that one). 0: one's being written this very moment, and nothing's copied
int drive_said(char message[300], char file[200]);
// How a sign-in goes, for another thread than the screen's: the state; with DRV_CODE the code, its address and how many
// seconds it's still good for
int drive_sign_is(char code[32], char url[128], int *left, char message[300]);

int drive_has_key(void);
int drive_signed_in(void);
// The "TVs and Limited Input" client of the same Google Cloud project as the PC's key (its files are
// only seen by the same project). Kept in ux0:data/LWDV00001/drive/account.txt; no build carries one.
// As it's typed, pasted or put on the card: its Client ID and secret, or the file with both that Google offers. NULL: it's
// taken (and signed out, if it's another one); else what's wrong with it. It writes to the card: not on the drawing thread
const char *drive_key_from(const char *text);
int drive_key_like(const char *id); // (it looks like a Client ID)
const char *drive_key_id(void);
void drive_load(void);
void drive_sign_in(void);  // (a thread: the code, then waits for the phone)
void drive_sign_out(void);
void drive_cancel(void);
int drive_stopping(void); // (1: it's been told to: whoever it waits for lets it go)
// A sync of the vault at root with Drive (a thread). folder: Drive's folder ("Lewd Vault", or
// "Lewd Vault (encrypted)" for an Untraceable vault; Drive's must then have the same password).
// key: the vault's, NULL without one. While it's open in the app, what the app has to do with it is drive_host's
enum { DRIVE_MAKE = 1,   // the folder is made in Drive if it isn't there (0: fetching a vault: it must be)
       DRIVE_SURE = 2,   // the user has said yes to drive.ask
       DRIVE_AUTO = 4 }; // by itself: only a vault that has been synced before; first it's looked whether there's anything new at all; and it gives up at once when there's no way through
int drive_sync(const char *root, const char *folder, int flags, const uint8_t *key); // (-1: something else of Drive's is on its way)
extern const LvHost *drive_host; // (NULL: nothing's ever open)
extern int (*drive_before)(void); // (the app's: called on the thread that syncs before the card's looked at, for what was still being written. 0: it couldn't be, and there's no sync)
const char *drive_last_sync(void);
int drive_goes_with(const char *folder, char *root, size_t cap, char at[20]); // (1: a vault on this Vita is synced with that folder in Drive: which, and when it was last in step)
// 1 when the vault at root has been synced with Drive from this Vita.
int drive_has_manifest(const char *root);
// A finished job's thread joined (its stack given back); called now and then from the main loop.
void drive_reap(void);

// The Vita's own files in Drive, in "Lewd Vault (Vita)" beside the vault's folder (signed in; a
// thread each; -1 when busy or signed out). Two-way Favourites: drive_favs_sync (also done after
// every vault sync) merges this Vita's favorites.tsv with Drive's; drive_favs_state goes 1 (busy),
// then 2 (DRIVE_FAV_MERGED ready: the app folds it in with lv_favs_merge, mine = the favourites now,
// base = DRIVE_FAV_START, keeps DRIVE_FAV_MERGED as DRIVE_FAV_BASE, and sets it back to 0) or 3
// (drive_favs_msg says why).
#define DRIVE_FAV_LOCAL "ux0:data/LWDV00001/favorites.tsv"
#define DRIVE_FAV_START "ux0:data/LWDV00001/drive/fav_start.tsv"
#define DRIVE_FAV_BASE "ux0:data/LWDV00001/drive/fav_base.tsv"
#define DRIVE_FAV_MERGED "ux0:data/LWDV00001/drive/fav_merged.tsv"
#define DRIVE_FAV_NOW "ux0:data/LWDV00001/drive/fav_now.tsv"
int drive_favs_sync(void);
extern volatile int drive_favs_state, drive_favs_added, drive_favs_removed, drive_favs_runs, drive_favs_fails;
extern char drive_favs_msg[160];
// A test kit report (the file at path) into "Lewd Vault (Vita)/Test reports" as name
int drive_send_report(const char *path, const char *name);
extern volatile int drive_report_state; // (0, 1 sending, 2 sent, 3 failed)
extern volatile int drive_side_busy;
