// Lewd Vault for the PS Vita: the phone app's library, full view and slideshow, native (vita2d), on
// the same vault folder as the PC and the phones (vault.c reads it the way src-tauri does).
//
// The vault is copied onto the memory card (USB or VitaShell's FTP) into ux0:data/LewdVault/; an
// Untraceable vault stays encrypted there and opens with its password. Views, hearts and time go
// into its views.csv, like on the PC, so copying the folder back carries them home.
//
// Touch works as on the phone (tap, drag, swipe, pinch); the buttons do it all too:
//   Library  D-pad/stick move · ✕ open (hold: quick actions) · L/R category · △ choose · □ filters ·
//            START slideshow · ○ next tab · SELECT cover
//   Viewer   ←/→ or L/R previous/next · ✕ play/pause or zoom · △ details · □ heart · ○ back
//   Video    ←/→ 10 s · stick scrubs · ↑ 2×/4× · ↓ loop on/off · L/R previous/next
//   Slideshow tab: the PC's level sessions (slideshow.c) or a simple one; Continue watching is shared
//            with the PC through the vault's _app/kv/resume.json
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/shellutil.h>
#include <psp2/display.h>
#include <psp2/ctrl.h>
#include <psp2/ime_dialog.h>
#include <psp2/io/devctl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <psp2/touch.h>
#include <psp2/kernel/threadmgr/callback.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <pthread.h>
#include <malloc.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include "core/quick.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vita2d.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H

#include "core/dump.h"
#include "core/trail.h"
#include "media/image.h"
#include "media/wide.h"
#include "media/mark.h"
#include "media/letter.h"
#include "media/webpanim.h"
#include "media/resize.h"
#include "media/cut.h"
#include "media/rounded.h"
#include "media/blocks.h"
#include "media/reel.h"
#include "media/small.h"
#include "media/sfx.h"
#include "core/card.h"
#include "core/shelf.h"
#include "core/lvcrypt.h"
#include "core/threads.h"
#include "core/vault.h"
#include "media/video.h"
#include "core/json.h"
#include "core/booru.h"
#include "core/shows.h"
#include "core/logos.h"
#include "core/jav.h"
#include "core/subs.h"
#include "core/drive.h"
#include "core/favmerge.h"
#include "core/pcsync.h"
#include "core/net.h"
#include "core/near.h" // (from one Vita to another: the sender's calls)
#include "media/stream.h"
#include "media/hls.h"
#include "media/remux.h"
#include "media/heads.h"
#include "media/shot.h"
#include "core/discover.h"
#include "core/conv.h"
#include "core/debrid.h"
#include "core/tmdb.h"
#include "core/manga.h"
#include "core/names.h"
#include "core/comics.h"
#include "core/mediainfo.h"

// The app, one translation unit: the shared parts (app/) and the screens (screens/), in this order (a part
// uses what comes before it; the few used earlier are declared ahead). core/ and media/ are compiled on
// their own (CMakeLists.txt).
#include "app/base.c"
#include "app/aside.c"
#include "app/theme.c"
#include "app/motion.c"
#include "app/ink.c"
#include "app/light.c"
#include "app/text.c"
#include "app/bigs.c"
#include "app/grid.c"
#include "app/config.c"
#include "app/speed.c"
#include "app/vault_state.c"
#include "app/ahead.c"
#include "app/pictures.c"
#include "app/tray.c"
#include "app/pools.c"
#include "app/touch.c"
#include "app/input.c"
#include "app/screens.c"
#include "app/turns.c"
#include "app/cards.c"
#include "app/flight.c"
#include "app/writer.c"
#include "app/kept.c"
#include "app/closed.c"
#include "app/undo.c"
#include "app/achievements.c"
#include "app/thumb_cache.c"
#include "app/netpics.c"
#include "screens/picker.c"
#include "screens/unlock.c"
#include "app/icons.c"
#include "app/qr.c"
#include "app/tabbar.c"
#include "app/widgets.c"
#include "app/spark.c"
#include "app/hold.c"
#include "app/decor.c"
#include "screens/library_tools.c"
#include "screens/slideshow.c"
#include "screens/pin.c"
#include "screens/privacy.c"
#include "screens/dupes.c"
#include "screens/livearea.c"
#include "app/gifplay.c"
#include "app/strips.c"
#include "app/loops.c"
#include "screens/library.c"
#include "screens/viewer.c"
#include "screens/video_controls.c"
#include "screens/subs.c"
#include "screens/viewer_nav.c"
#include "screens/next_up.c"
#include "screens/held.c"
#include "screens/clean.c"
#include "screens/comic_pages.c"
#include "screens/reader.c"
#include "screens/viewopt.c"
#include "screens/filmstrip.c"
#include "screens/slide_bar.c"
#include "screens/viewer_draw.c"
#include "screens/settings.c"
#include "screens/onboarding.c"
#include "screens/cover.c"
#include "app/lifecycle.c"
#include "screens/web.c"
#include "screens/web_loops.c"
#include "screens/rear.c"
#include "screens/wifi_check.c"
#include "screens/own_tags.c"
#include "screens/wifi.c"
#include "screens/shows.c"
#include "screens/jav.c"
#include "screens/vbrowse.c"
#include "screens/episodes.c"
#include "screens/debrid_ui.c"
#include "screens/tmdb_ui.c"
#include "screens/ep_play.c"
#include "screens/ep_sources.c"
#include "screens/manga_ui.c"
#include "screens/favs.c"
#include "screens/comics.c"
#include "screens/carry_on.c"
#include "screens/wifi_sync.c"
#include "screens/near.c"
#include "screens/closed_ui.c"
#include "app/synced.c"
#include "screens/drive_ui.c"
#include "screens/browser_setup.c"
#include "app/accent.c"
#include "app/memory.c"
#include "app/debug.c"
#ifdef LV_TESTKIT
#include "app/testkit.c"
#endif

// What's said (say()), a glass pill over the tab bar: it springs up and opens to its words' width, goes over to
// another message without closing, and sinks back when it has been read
// What goes on, at the end of its words: three little balls jumping one after another, flattened a touch as they land.
// Over, they roll into one, and that's its check: it pops, with a ring and sparks (u: frames since)
static void going_mark(float cx, float cy, unsigned over) {
  const float in_ = over ? cv_out3(run(over, 13)) : 0, t = turning(40);
  SOFT(1);
  if (in_ < 1) for (int k = 0; k < 3; k++) {
    float u = t - k * 0.17f; u -= floorf(u);
    const float air = 0.72f, v = u / air, up = u < air ? 4 * v * (1 - v) : 0, land = u < air ? 0 : sinf((u - air) / (1 - air) * 3.14159f), fast = u < air ? fabsf(1 - 2 * v) : 0;
    const float sx = 1 + 0.2f * land - 0.12f * fast, sy = 1 - 0.24f * land + 0.16f * fast, r = 4 + 2 * in_, still = 1 - in_;
    const float x = cx + (k - 1) * 11 * still, y = cy + 4.5f - 11 * up * still - 4.5f * in_ + (1 - sy) * r;
    rrect_round(x - r * sx, y - r * sy, 2 * r * sx, 2 * r * sy, r * fminf(sx, sy), with_alpha(mix_col(ACC, RGBA(255, 228, 236, 255), k * 0.24f), 250));
  }
  if (!over || in_ <= 0.35f) return;
  const float w = run(over, 30), pop = cv_back(cv_part(w, 0.12f, 0.62f));
  if (pop > 0.01f) circle(cx, cy, 11.5f * pop, ACC);
  { GROUP(0, 0, 0.4f + 0.6f * pop, cx, cy, cv_part(w, 0.2f, 0.5f)); icon("check", cx, cy, RGBA(20, 12, 16, 255)); }
}
static void message_draw(void) {
  static Spring up_sp; static unsigned was_at;
  going_look();
  const int on = frame_no + 8 < message_until && screen != S_COVER && screen != S_CALC;
  if (screen == S_COVER || screen == S_CALC || undo_t > 0.01f) up_sp = (Spring){0}; // (a delete's pill, in the same place: only that)
  const float up = undo_t > 0.01f ? 0 : spring(&up_sp, on, on ? 0.27f : 0.3f, on ? 0.7f : 1, 0.004f);
  if (up <= 0.004f) { was_at = 0; return; }
  // (an icon at its front, from what it says: done, a problem, something going, a heart, the battery saver)
  const char *mi = NULL;
  int errk = err_at && (int)(err_at - message_at) >= -1 && (int)(err_at - message_at) <= 1 ? err_kind : 0; // (2 went wrong, 1 not allowed)
  if (errk == 2) mi = "alert";
  else if (errk == 1) mi = "info";
  else if (strstr(message, "Unlocked") || strstr(message, "lock off")) mi = "unlock";
  else if (strstr(message, "lock") && !strstr(message, "unlock to")) mi = "lock";
  else if (strstr(message, "Battery saver")) mi = "eco";
  else if (strstr(message, "Deleting") || strstr(message, "Moving")) mi = "hourglass";
  else if (strstr(message, "can't") || strstr(message, "couldn't") || strstr(message, "isn't") || strstr(message, "ailed") || strstr(message, "Still no") || strstr(message, "No ") == message || strstr(message, "rror")) mi = "info";
  else if (strstr(message, "Favourites") && !strstr(message, "out of")) mi = "heart_fill";
  else if (strstr(message, "Saved") || strstr(message, "Deleted") || strstr(message, "Moved") || strstr(message, "ready") || strstr(message, "Unlocked") || strstr(message, "Done") || strstr(message, "done")) mi = "check";
  const int goes = going.at != 0; // (what goes on: its mark after the words, not one before them)
  if (goes) mi = NULL;
  const float room = W - 100 - (mi ? 28 : 0), wide = text_w(16, message), want = fminf(wide, room) + 44 + (mi ? 28 : 0) + (goes ? 48 : 0); // (a long title in it: cut to fit)
  // (from two thirds of its width as it comes up; from the last one's, when that's still there)
  const float w = roundf(follow_from(key_of(16, 1, 1), want * 0.66f, want, 0.36f)), x = floorf(W / 2 - w / 2), y = H - BAR - 58 - roundf(follow(key_of(16, 2, 1), foot_no == drawn_no ? foot_h : 0));
  const unsigned said = was_at && was_at != message_at ? message_at : 0; // (another one, while this one's up: its words come in alone)
  if (!was_at) was_at = message_at;
  const float words = goes ? 1 : said ? cv_out2(run(said, 14)) : 1, sa = errk == 2 ? run(message_at, 26) : 1; // (went wrong: a little shake, as a no)
  GROUP((sa < 1 ? sinf(sa * 38) * 6 * (1 - sa) : 0), (1 - up) * 30, 0.88f + 0.12f * up, W / 2, y + 20, up * 1.3f);
  rrect_round(x, y + 3, w, 40, 20, RGBA(0, 0, 0, 80));
  rrect_round(x, y, w, 40, 20, with_alpha(mix_col(SURF2, RGBA(0, 0, 0, 255), 0.35f), 221));
  rrect_round(x + 1, y, w - 2, 40, 20, with_alpha(TEXT, 26));
  rrect_round(x + 2, y + 1, w - 4, 38, 19, with_alpha(mix_col(SURF2, ACC, 0.2f), 221));
  rrect_round(x + 8, y + 2, w - 16, 15, 7.5f, with_alpha(TEXT, 15));
  if (goes) {
    const float cx = x + w - 38;
    if (going.over) {
      const float pu = run(going.over + 5, 30);
      if (frame_no >= going.over + 5) pop_ring_at(going.over + 5, cx, y + 20, 12, ACC);
      if (frame_no >= going.over + 5 && pu < 1) { SOFT(1); const float e = cv_out3(pu); for (int k = 0; k < 8; k++) { const float an = k * 0.7854f + 0.4f, d = 12 + e * (16 + (k & 1) * 8); circle(cx + cosf(an) * d, y + 20 + sinf(an) * d, 2.6f * (1 - pu), with_alpha(k & 1 ? ACC : TEXT, (int)(230 * (1 - cv_in2(pu))))); } }
    }
    GROUP(0, 0, going.over ? 1 + (pop_sc_at(going.over + 5) - 1) * 0.6f : 1, cx, y + 20, 1);
    going_mark(cx, y + 20, going.over);
  }
  CLIP(x + 6, y - 10, x + w - 6, y + 50);
  if (goes) { roll_text(key_of(16, 3, 1), x + 22, y + 26, with_alpha(TEXT, 240), 16, message, 0); return; } // (only the letters that differ go over)
  if (mi) icon_pop(mi, x + 26, y + 20, cv_back(run(message_at, 20)), with_alpha(errk == 2 ? RGBA(255, 110, 110, 255) : mi[0] == 'i' ? ACC2 : ACC, 240));
  { GROUP(0, (1 - words) * 12, 1, 0, 0, words); text_fit(floorf(W / 2 + (mi ? 14 : 0) - (goes ? 24 : 0) - fminf(wide, room) / 2), y + 26, with_alpha(TEXT, 240), 16, message, (int)room); }
}
static void janitor(void);
static void warm_icons(void);
static void accent_follow(void);
int main(void) {
  heap_start = sbrk(0);
  lv_file_rest = file_rest;
  sceIoMkdir("ux0:data", 0777);
  sceIoMkdir(DATA, 0777);
#ifndef LV_DEBUG
  // (the trails older builds kept: nothing the app reads)
  sceIoRemove(DATA "/save_trail.txt");
  sceIoRemove(DATA "/video_trail.txt");
#endif
#ifdef LV_TESTKIT
  tk_boot(); // (the last run's log kept, and a crash report if it ended without a goodbye)
  { extern void lv_objects_begin(const char *path); lv_objects_begin(DATA "/objects.txt"); }
#ifdef LV_STRICT
  { extern void lv_strict_begin(const char *path); lv_strict_begin(DATA "/strict.txt"); }
#endif
#endif
  sceSysmoduleLoadModule(SCE_SYSMODULE_IME);
  SceAppUtilInitParam ip;
  SceAppUtilBootParam bp;
  memset(&ip, 0, sizeof ip);
  memset(&bp, 0, sizeof bp);
  sceAppUtilInit(&ip, &bp);
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
  pin_to_core(0); // (the drawing thread on the first core; the work on the other two)
  main_thread = sceKernelGetThreadId();
  tex_no_room = release_hidden_now;
  // (the videos played last time, still on the card: they were only for playing, and can be large)
  {
    static const char *const tmp[] = {"play.mp4", "play.webm", "play0.mp4", "play0.webm", "play1.mp4", "play1.webm", "conv480.mp4", "play.mp4.part", "play.webm.part", NULL};
    for (int k = 0; tmp[k]; k++) { char p[96]; snprintf(p, sizeof p, DATA "/%s", tmp[k]); sceIoRemove(p); }
  }
  // (a bigger per-frame vertex pool than vita2d's 1 MB: room to spare on the busiest screen)
  vita2d_init_advanced(POOL_SIZE);
  ink_start();
  marks_make();
  splash_tex = vita2d_load_PNG_file("app0:splash.png");
  sfx_init(); // (no sounds read yet)
  vita2d_set_clear_color(BG);
  vita2d_set_vblank_wait(0); // (main's loop waits with sceDisplayWaitVblankStartCB)
  pgf = vita2d_load_default_pgf();
  rnd_state ^= (unsigned)time(NULL);
  cfg_load();
  apply_power(cfg.eco); // (the clocks: the battery saver's, or the highest)
  { extern int lv_video_sys_only; lv_video_sys_only = cfg.vsys; lv_video_even = !cfg.motion; lv_video_notes = DATA "/video.txt"; lv_video_ready = &READY; lv_trash_first = lv_video_forget; }
  { // the days opened in a row (a day by the Vita's own clock)
    struct tm l; lv_local_tm(time(NULL), &l);
    int today = (l.tm_year + 1900) * 372 + l.tm_mon * 31 + l.tm_mday; // (a day's number: only "the same" and "the next" matter)
    time_t y = time(NULL) - 86400; struct tm ly; lv_local_tm(y, &ly);
    int yesterday = (ly.tm_year + 1900) * 372 + ly.tm_mon * 31 + ly.tm_mday;
    streak_was = cfg.streak_best;
    if (cfg.streak_day != today) {
      cfg.streak_n = cfg.streak_day == yesterday ? cfg.streak_n + 1 : 1;
      cfg.streak_day = today;
      if (cfg.streak_n > cfg.streak_best) cfg.streak_best = cfg.streak_n;
      cfg_save();
    }
  }
  text_pct = cfg.tscale ? cfg.tscale : 100;
  apply_theme(); // (the background and accent chosen, from the first screen on)
  vita2d_set_clear_color(BG);
  sfx_pack(SND_PACKS[cfg.sndpack]);
  show_load();
  drive_load();
  sfx_volume(cfg.sounds); // (on: the pack's read now, on a thread of its own, and the sound of the start plays once it's here)
  sfx(SFX_START);

  workers_start();
  SceUID pt = sceKernelCreateThread("lv_power", power_main, 0x10000100, 0x10000, 0, 0, NULL);
  if (pt >= 0) sceKernelStartThread(pt, 0, NULL);
  saver_start();
  drive_before = saver_through;
  kept_start();
  closer_start();
  lv_net_tell = lv_trail;
  closed_start();
  fz_start();
  // (no network at start: libcurl and OpenSSL are started by the first thread that fetches, when the
  //  Browser, Drive or the rest is first used; a Library-only session never starts them)

  find_vaults();
  pin_load();
  // started from a frame of the LiveArea: that vault (after the PIN, if there is one)
  {
    char param[1024] = "";
    if (sceAppMgrGetAppParam(param) >= 0) launch_to = la_target(param);
    la_from_frame = launch_to;
#ifdef LV_TESTKIT
    snprintf(tk_boot_param, sizeof tk_boot_param, "%s", param);
#endif
    if (launch_to) LOG("started from the LiveArea: %s\n", param);
  }
  // (with a PIN: the vault opens first, behind the loading screen; the pad comes once it's open)
  static int pin_after_load;
  pin_after_load = pin.on;
  open_start_vault();
  helpers_ready();
  lv_net_warm(); // (the network's base, on a thread of its own: the online light and the Browser never wait for it)

  unsigned idle_save = 0;
  for (;;) {
    clock_on(sceKernelGetProcessTimeWide());
    theme_on();
#ifdef LV_DEBUG
    uint64_t perf_t0 = sceKernelGetProcessTimeWide();
    marks_on = !(frame_no >> 5 & 1);
#endif
    PT0();
    read_input();
    // (frames with nothing pressed, touched or still moving: the card writes wait for these, so the
    //  text of a big index is never built while a finger or a scroll is moving)
    if (in.now || in.touching || fabsf(scroll_v) > 0.5f || fabsf(wscroll_v) > 0.5f) still_frames = 0; else still_frames += beats;
    int still = still_frames > 20 && !fade_tex; // (nor while a slideshow fades)
    rear_apply(); // (the rear touchpad: what each half does)
    PT("read_input");
    if (frame_no < splash_until) { in.pressed = 0; in.tap = 0; in.touching = 0; } // (nothing happens under the loading screen)
    cel_watch(); // (a milestone reached: its card, once ever; a tap puts it away)
    // (the sounds in this screen's flavour: soft where something's looked at, snappy in the Browser)
    charge_watch();
    err_watch();
    sfx_flavor(screen == S_VIEWER || screen == S_READER || screen == S_SHOW || screen == S_BOOK ? 1
               : screen == S_WEB || screen == S_WEBVIEW || screen == S_VIDEOS || screen == S_MANGA || screen == S_COMICS ? 2 : 0);

    undo_watch(); // (a delete's Undo: a tap on its pill, or △, puts the items back)
    batt_watch(); // (the battery low for the first time: a card saying so, once; a tap or a button puts it away)
    // (under the loading screen, some of them a frame: the letters the screens use most drawn into their sheet
    //  now, so the first time a screen shows text at that size it isn't drawing them then)
    {
      static const char LETTERS[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,:;!?'\"()-+/%&";
      if (pin_after_load && frame_no < splash_until && frame_no > 20 && frame_no < 25) { // (the PIN screen's own, if it's next)
        if (frame_no == 21) pin_make_keys();
        else if (frame_no == 22) face_w_raw(TITLE, 30, "Enter your PINot hamkWlcsi");
        else if (frame_no == 23) face_w_raw(0, 40, "0123456789");
        else face_w_raw(0, 24, "OK\u232b");
      }
      // (then the headings' of pages not opened yet, their titles' as they grow, and what isn't a letter in a line of text, two a
      //  frame while nothing's being done: a page's first frame drew them all)
      static const char SIGNS[] = "\u00b7\u2026\u203a\u2605\u2713\u2019\u201c\u201d\u2013\u2014\u2665\u00d7\u00e9", GROWN[] = "EpisodesComicsJAVBrowser";
      static const struct { short of; const char *l; } LATER[] = {
        {13, LETTERS}, {14, LETTERS}, {15, LETTERS}, {16, LETTERS}, {17, LETTERS}, {18, LETTERS}, {20, LETTERS}, {12, LETTERS}, {11, LETTERS}, {FACED(TITLE, 22), LETTERS}, {FACED(TITLE, 15), LETTERS}, {22, LETTERS},
        {FACED(TITLE, 28), LETTERS}, {10, LETTERS}, // (every size used more than a few times: under the loading screen)
        {FACED(TITLE, 17), LETTERS}, {FACED(TITLE, 18), LETTERS}, {FACED(TITLE, 20), LETTERS}, {30, GROWN}, {31, GROWN}, {32, GROWN}, {33, GROWN}, {34, GROWN},
        {13, SIGNS}, {14, SIGNS}, {15, SIGNS}, {16, SIGNS}, {17, SIGNS}, {18, SIGNS}, {12, SIGNS}, {FACED(TITLE, 24), LETTERS}, {FACED(TITLE, 16), LETTERS}, {FACED(TITLE, 26), LETTERS}, {FACED(TITLE, 19), LETTERS}, {FACED(TITLE, 14), LETTERS}};
      enum { UNDER = 14 };          // (how many of those the loading screen has the time for)
      static unsigned later, letter; // (which of those, and how far into its letters)
      const int few = frame_no < splash_until ? frame_no > 2 && later < UNDER ? 26 : 0 : still_frames > 30 ? 2 : 0;
      for (int n = 0; n < few && later < COUNT(LATER) && (few == 2 || later < UNDER); n++) {
        const unsigned char *at = (const unsigned char *)LATER[later].l + letter;
        const int l = *at < 0x80 ? 1 : *at < 0xE0 ? 2 : 3;
        char one[4] = "";
        memcpy(one, at, (size_t)l);
        face_w_raw(LATER[later].of / 1000, LATER[later].of % 1000, one);
        letter += (unsigned)l;
        if (!LATER[later].l[letter]) { later++; letter = 0; }
      }
    }
    // (and the sites' logos, asked for now rather than the first time they're shown)
    if (frame_no == 6) sfx_warm();
    if (frame_no < splash_until && frame_no > 10) warm_icons();
    if (frame_no < splash_until && frame_no > 24 && frame_no % 4 == 0 && cfg.vault[0]) { if (tray_sheets(&lib_tray) < SHEETS) tray_ready(&lib_tray, SHEETS); else if (slabs_ready()) cat_room(); } // (the Library's, its moving previews' and the catalogues')
    if (screen == S_WEB && still_frames > 60 && every(20) && !mem_short(48u << 20)) { if (cat_room()) pages_ready(); } // (Episodes' and Comics', from the Browser)
    if ((frame_no < splash_until && frame_no % 4 == 2) || (still_frames > 60 && every(30))) ink_ahead_page();
    if (ep_spare[0].t || ep_tray.sheet[0]) area_held[A_VIDEOS] = 1; // (made before the page was ever opened: given back all the same as memory gets short)
    logos_take();
#ifdef LV_TESTKIT
    if (frame_no >= splash_until) { tk_frame_input(); PT("the kit's own tests"); }
#endif
    if (in.touching || in.tap) touch_mode = 1;
    else if (in.pressed || fabsf(in.lx) > 0.5f || fabsf(in.ly) > 0.5f || fabsf(in.rx) > 0.5f) touch_mode = 0;
    // touch lock: nothing gets through but SELECT (the disguise still works)
    if (screen != S_PIN && screen != S_CALC && touch_lock_filter()) {
      in.pressed &= SCE_CTRL_SELECT;
      in.now = 0;
      in.tap = in.dbl = in.touching = in.flicked = 0;
      in.lx = in.ly = in.bdx = in.bdy = in.drag_dx = in.drag_dy = 0;
      in.back_on = 0;
    }
    // the left stick as the D-pad, on every screen and in every window; but where it moves what's looked at, or scrubs
    // (in the full views and the reader only while a window's up there: the details, Viewing, the save's page)
    {
      const int view = screen == S_VIEWER || screen == S_WEBVIEW || screen == S_READER;
      const int win = vo_open || (screen == S_VIEWER ? details : screen == S_WEBVIEW ? wdetails || sw_on : ro_open);
      if (screen != S_TEST && !dlp_open && (!view || win)) { in.pressed |= stick_dirs(); if (view) in.lx = in.ly = 0; }
    }
    // textures let go three frames ago or more: the GPU is done with them (vita2d has two frames in
    // flight at most), so they're freed without waiting for it
    if (npending) { free_due(0); PT("textures freed"); }
    bigs_look();
    cm_net_tick();
    gif_reap();
    ink_turn();
    ring_off = 0;
    videos_close_now();
    PT("videos closed");
    // (a backup for the sleep callback: the wall clock jumped, but frames don't take seconds;
    //  looked at twice a second, not every frame)
    // (and only when the app itself didn't run meanwhile: a frame that hung for seconds (the memory card
    //  busy, a slow page) isn't a sleep; it put the PIN pad up in the middle of things)
    if (every(30)) {
      static time_t last_wall;
      static uint64_t last_run;
      time_t now_wall = time(NULL);
      uint64_t now_run = sceKernelGetProcessTimeWide();
      long long ran_s = last_run ? (long long)((now_run - last_run) / 1000000ull) : 0;
      if (last_wall && now_wall - last_wall > 6 && now_wall - last_wall - ran_s > 6) woke = 1;
      last_wall = now_wall; last_run = now_run;
    }
    if (going_away) {
      // (the PS button: nothing keeps playing behind the LiveArea, and nothing is left unsaved)
      going_away = 0;
      cm_net_away();
#ifdef LV_TESTKIT
      tk_put_away();
#endif
      if (vid && !lv_video_paused(vid)) { lv_video_pause(vid, 1); slept_playing = 1; }
      if (wv_vid) { web_slept = !lv_video_paused(wv_vid); if (web_slept) lv_video_pause(wv_vid, 1); wv_note(); } // (kept now: it goes on from here even if the app's closed from the LiveArea)
      slideshow = 0;
      if (loaded_vault) { undo_commit(); save_edits_now(); views_save_async(); resume_save(); tint_save(cache_dir, vault.has_key); saver_flush(); } // (on the card before the app can be closed from the LiveArea: queued wasn't enough)
      flush_settings();
      put_away++;
      saver_flush();
      plain_wipe_ask(); plain_wipe_try();
    }
    power_watch();
    card_said();
    vaults_take();
    if (woke) {
      woke = 0;
#ifdef LV_TESTKIT
      if (T.active) {} else // (a test running: it can't type the PIN, and would wait out its time behind it)
#endif
      if (pin.on && pin.on_wake && screen != S_PIN) { slideshow = 0; pin_lock(screen == S_COVER ? cover_return : screen); } // (first: it's up in the very next picture)
      apply_power(eco_on);
      loops_yield(); // (the decoder it had is gone)
      lv_net_reset();
      // (the vault's card looked at once: an SD2Vita can take a moment to come back after a sleep, or not
      //  come back; then it's said, before a change fails to be written unexplained)
      if (loaded_vault) card_ask(vault.root);
      // (the Library's video: opened again, on from where it was. One in a held card starts anew by itself)
      if (held.plays) held_stop();
      else if (screen == S_VIEWER || (screen == S_PIN && pin_return == S_VIEWER) || (screen == S_COVER && cover_return == S_VIEWER)) view_woke();
      else if (vid) stop_video();
      // (a Browser video playing when it slept: opened again on what's there of it, its download going on
      //  from there, and played on from where it was (web_woke))
      if ((screen == S_WEBVIEW || (screen == S_PIN && pin_return == S_WEBVIEW) || (screen == S_COVER && cover_return == S_WEBVIEW)) && wv >= 0 && wv < nposts && lv_post_is_video(&posts[wv]) && (wv_vid || wv_loading || wv_asked)) web_woke();
      else if (wv_vid) { wv_note(); video_close_later(wv_vid); wv_vid = NULL; }
      // (the Wi-Fi transfer's socket doesn't outlive a sleep: a fresh one)
      if (wf_run) { const int near_too = wf_for == WF_NEAR; wf_stop(); wf_last[0] = 0; if (screen == S_WIFI) wf_start(WF_ALL); else if (near_too) near_woke(); } // (Drive's page starts its own)
      synced_soon();
    }
    { // (the photo Browser come to from elsewhere (the tabs, the Library): its own search back, not a video row's)
      static int scr_prev = -1;
      if (screen == S_WEB && scr_prev != S_WEB && scr_prev != S_WEBVIEW && scr_prev != S_VIDEOS && scr_prev != S_PIN && wq_hidden && wvgrid < 0) { wq_unhide(); web_search(); }
      scr_prev = screen;
    }
    if (pin_after_load && screen != S_UNLOCKING && load_state != 1 && frame_no >= splash_until) { // (the loading screen, still up, turns into the PIN screen)
      const int up = splash_until && frame_no < splash_until + 2 && screen != S_PIN;
      pin_after_load = 0; pin_lock(screen);
      if (up && screen == S_PIN) pin_from_loading();
    }
    // (a video playing, or a slideshow: the Vita doesn't dim or sleep)
    if ((vid && !lv_video_paused(vid)) || (wv_vid && !lv_video_paused(wv_vid)) || (screen == S_VIEWER && slideshow) || (drive.state == DRV_SYNCING && !drive.quiet) || drive.state == DRV_CODE || wf_run || near_busy() ||
        (wv_loading && debrid_wait.stage) || lv_stream_busy() || msave_on || conv_on) { // (and while a video downloads or a chapter is saved: sleep would cut the Wi-Fi)
      // (once a second: the dimming and sleep timers are minutes long, a call every frame is wasted)
      static unsigned tick_at;
      if (frame_no - tick_at >= 60) { tick_at = frame_no; sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT); }
    }
    // (an offline copy being saved, a chapter, a conversion: the PS button is held until it's done,
    //  since leaving suspends the app and cuts the download; it works again as soon as it finishes)
    {
      static int locked, events;
      int want = 0; // (never held: leaving the app is always allowed; what was downloading is stopped)
      if (want != locked) {
        if (!events) { sceShellUtilInitEvents(0); events = 1; }
        if (want) sceShellUtilLock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN);
        else sceShellUtilUnlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN);
        locked = want;
      }
    }
    PT("frame start");
    if (loaded_vault) take_results();
    PT("take_results");
    if (web_started) web_take_results();
    PT("web_take_results");
    if (loaded_vault) wf_take();
    debrid_step(0); tmdb_step();
    wf_sync_tick();
    synced_tick();
    synced_auto();
    msave_take();
    conv_take();
    favs_drive_take();
    if (every(30) && screen != S_WEBVIEW) plain_wipe_soon();
    // (filtered and sorted again: at once where the Library shows; elsewhere, a chapter or a Wi-Fi batch
    //  coming in, at most every 3/4 s: a big vault's sort isn't done frame after frame)
    static unsigned refilter_last;
    search_step();
    if (refilter_wanted && loaded_vault && !search_on && ((!synced_pours() && (screen == S_LIBRARY || screen == S_VIEWER)) || frame_no - refilter_last >= 45)) {
      refilter_wanted = 0;
      refilter_last = frame_no;
      int keep = sel >= 0 && sel < nshown ? shown[sel] : -1; // (the card chosen stays chosen)
      int keep_v = vk >= 0 && vk < nshown ? shown[vk] : -1;  // (and the one open in the full view)
      refilter();
      for (int k = 0; k < nshown; k++) { if (shown[k] == keep) sel = k; if (shown[k] == keep_v) vk = k; }
      if (vk >= nshown) vk = nshown ? nshown - 1 : 0;
      if (lmove.from > nshown) lmove.from = 0;
      if (sel >= nshown) sel = nshown ? nshown - 1 : 0;
    }
    if (screen == S_WEB || screen == S_VIDEOS || screen == S_MANGA || screen == S_COMICS) browser_screen = screen;
    store_take();
    // (the header and the tab bar: tucked only while the Library or the Browser scrolls down)
    if (screen != S_LIBRARY && screen != S_WEB && screen != S_VIDEOS && screen != S_COMICS && screen != S_SETTINGS && screen != S_VIEWER && screen != S_WEBVIEW) chrome_target = 0; // (a full view: its page is as it was left)
    { static Spring tuck; chrome_hide = spring(&tuck, chrome_target, 0.38f, 1, 0.002f); } // (snappy, but it sets off and stops softly)
    if (every(30)) la_poll_events();
    if (wf_run && wf_for != WF_NEAR && screen != (wf_for == WF_KEY ? S_DRIVE : S_WIFI) && screen != S_COVER) wf_leave(); // (the server only while its screen is open)

    // the keyboard's answer
    if (ime_open) {
      static char got[6200]; // (an API key can be long, and the keyboard takes 2,048 letters)
      int r = ime_poll(got, sizeof got);
      if (r == 1 && ime_for == 1) { snprintf(password, sizeof password, "%s", got); load_state = 0; screen = S_UNLOCKING; }
      if (r == 1 && ime_for == 3) { char clean[128]; snprintf(cfg.wquery, sizeof cfg.wquery, "%s", lv_booru_clean(got, clean, sizeof clean)); ac_build(cfg.wquery); sheet = SH_NONE; screen = S_WEB; web_search(); }
      if (r == 1 && ime_for == 4 && item_tags_put(got)) sfx(SFX_DONE);
      if (r == 1 && ime_for == 5 && got[0]) saved_add_current(got);
      if (r == 1 && ime_for == 6) batch_add_tag(got);
      if (r == 1 && ime_for == 18) batch_collection(got);
      if (r == 1 && ime_for == 19) mypre_save(got);
      if (r == 1 && ime_for == 7 && got[0]) drive_key_typed(0, got);
      if (r == 1 && ime_for == 14 && got[0]) add_site_start(got);
      if (r == 1 && ime_for == 20) snprintf(own_tags, sizeof own_tags, "%s", got);   // (your own source's tags)
      if (r == 1 && ime_for == 22 && got[0]) otag_add(got); // (a tag of your own, for a save)
      if (r == 1 && ime_for == 21) snprintf(own_title, sizeof own_title, "%s", got); // (and its name)
      if (r == 1 && ime_for == 24) snprintf(own_addr, sizeof own_addr, "%s", got); // (and its address)
      if (r == 1 && ime_for == 25) ep_search(got);
      if (r == 1 && ime_for == 15) { snprintf(mg.query, sizeof mg.query, "%s", got); mg_search(); }
      if (r == 1 && ime_for == 17 && got[0]) { snprintf(conv_keys[conv_sel], sizeof conv_keys[conv_sel], "%s", got); conv_keys_save(); sfx(SFX_DONE); say("Key saved"); }
      if (r == 1 && ime_for == 16 && got[0]) { for (char *c = got; *c; c++) if (*c == ',' || *c == '"') *c = ' '; snprintf(sw_cat, sizeof sw_cat, "%s", got); lv_utf8_whole(sw_cat); int n = sw_ncats(); sw_catsel = n - 2; for (int k = 0; k < n - 1; k++) if (!strcasecmp(sw_cat_name(k), sw_cat)) { sw_catsel = k; break; } if (sw_catsel == 0) sw_cat[0] = 0; }
      if (r == 1 && ime_for == 9) { snprintf(whidden, sizeof whidden, "%s", got); hidden_save(); web_search(); }
      if (r == 1 && ime_for == 26 && got[0]) debrid_key_set(got);
      if (r == 1 && ime_for == 27 && got[0]) tmdb_key_set(got);
      if (r == 1 && ime_for == 10 && got[0]) { snprintf(wkey_user, sizeof wkey_user, "%s", got); wkey_ask = 1; }
      if (r == 1 && ime_for == 11 && got[0]) { snprintf(wkeys[cfg.site], sizeof wkeys[cfg.site], "%s %s", wkey_user, got); wkeys_save(); sfx(SFX_DONE); if (vb_key_src >= 0) { int k = vb_key_src; vb_key_src = -1; screen = S_VIDEOS; vb_open(k); } else web_search(); }
      if (r != 0 && ime_for == 11 && !got[0]) vb_key_src = -1;
      if (r == 1 && (ime_for == 12 || ime_for == 13)) {
        int ok = strlen(got) >= 4 && strlen(got) <= 6 && strspn(got, "0123456789") == strlen(got);
        if (!ok) { sfx_nope(); say("A PIN is 4 to 6 digits"); }
        else { pin_set(got, ime_for == 13); sfx(SFX_DONE); say(ime_for == 12 ? "PIN lock on" : "Decoy PIN set: \u2194 on its row picks the vault it opens"); }
        memset(got, 0, sizeof got);
      }
      if (r == 1 && ime_for == 8 && got[0]) drive_key_typed(1, got);
      if (r == 1 && ime_for == 2) { lsheet = LS_NONE; snprintf(query, sizeof query, "%s", got); cat = -1; search_changed(); screen = S_LIBRARY; }
      if (r != 0) memset(&in, 0, sizeof in);
      else in.pressed = 0, in.tap = 0;
    }
    // (a screen left: the pictures it had asked for and no other screen shows are dropped, not
    //  fetched and decoded for nothing in the background)
    {
      static int last_screen = -1;
      // (back after twenty seconds or more in the Browser, by its tab: everything's shown again, from the top. Not when something was
      //  opened from its own rows, nor when it was opened to show something)
      static unsigned lib_left = 0u - 3000; // (when the Browser's pages were gone to; 0: not. As the app starts: long ago)
      const int browsing = screen == S_WEB || screen == S_VIDEOS || screen == S_MANGA || screen == S_COMICS;
      if (browsing && !lib_left) lib_left = frame_no | 1;
      if (screen == S_LIBRARY && loaded_vault) {
        if (lib_left && frame_no - lib_left >= 20 * 60 && cfg.lmode && !book_inside && locate_item < 0 && mode_said_at != now_at()) {
          cfg.lmode = 0; mode_said = -1; cfg_save(); refilter(); sel = 0; scroll = 0; scroll_v = 0;
        }
        lib_left = 0;
      }
      if (screen != last_screen && last_screen >= 0) {
        int was = last_screen, now = screen;
        int lib_was = was == S_LIBRARY || was == S_VIEWER || was == S_SHOW || was == S_SETTINGS;
        int lib_now = now == S_LIBRARY || now == S_VIEWER || now == S_SHOW || now == S_SETTINGS;
        if (lib_was && !lib_now && loaded_vault) ask_thumbs(NULL, 0);
        if ((was == S_WEB || was == S_WEBVIEW) && now != S_WEB && now != S_WEBVIEW && web_started) ask_previews(NULL, 0);
        if (was == S_WEBVIEW && web_started) np_wake(&web_pics); // (the grid's previews go on: web_next)
        if (was == S_MANGA && now != S_MANGA) mg_drop_covers();
        if ((was == S_VIDEOS && now != S_VIDEOS) || (was == S_COMICS && now != S_COMICS && now != S_BOOK && now != S_READER)) ep_let_go(was == S_COMICS);
        if ((was == S_BOOK || was == S_READER) && now != S_BOOK && now != S_READER && cb_on) cm_find_stop();
        if (was == S_LIBRARY) held_stop();
        if (was == S_FAVS && now != S_FAVS) fav_drop_wants();
        if (shown_custom && now != S_VIEWER) { shown_custom = 0; refilter(); } // (a slideshow of the chosen ones, done)
        // (the slideshow's list on its page and through a slideshow; the Library's own back after)
        if (loaded_vault && now == S_SHOW && !show_pool) { show_pool = 1; refilter(); }
        else if (loaded_vault && show_pool && now != S_SHOW && now != S_VIEWER) {
          int keep = sel >= 0 && sel < nshown ? shown[sel] : -1; // (the Library's choice kept on the same one)
          show_pool = 0; refilter();
          for (int k = 0; k < nshown; k++) if (shown[k] == keep) { sel = k; break; }
          if (sel >= nshown) sel = nshown ? nshown - 1 : 0;
        }
      }
      last_screen = screen;
    }
    janitor(); // (the parts not on screen give their memory back)
    near_tick();
    accent_follow();
    // three fingers tapped together: the calculator, from anywhere, at once
    if (in.panic && screen != S_CALC && screen != S_UNLOCKING && screen != S_PICK) {
      if (vid) lv_video_pause(vid, 1);
      if (wv_vid) lv_video_pause(wv_vid, 1);
      slideshow = 0;
      tl_on = 0;
      if (screen == S_COVER) screen = cover_return;
      calc_open(screen);
      memset(&in, 0, sizeof in);
    }
    // SELECT: the cover, from anywhere (and back)
    if (in.pressed & SCE_CTRL_SELECT) {
      if (screen == S_COVER) screen = cover_return;
      // (the calculator: SELECT again gets back, past the PIN pad when there's a PIN)
      else if (screen == S_CALC) { if (pin.on) { int back = calc_return; calc_reset(); pin_lock(back); } else calc_leave(); }
      else if (screen != S_UNLOCKING && screen != S_CALC) {
        if (vid) lv_video_pause(vid, 1);
        if (wv_vid) lv_video_pause(wv_vid, 1);
        slideshow = 0;
        tl_on = 0;
        if (cfg.hide) calc_open(screen);
        else { cover_return = screen; screen = S_COVER; }
      }
      in.pressed = 0;
    }

    PT("before drawing");
    // (sceAvPlayer swaps internal frame pointers on acquisition: sync GPU before acquiring its next frame.
    //  FFmpeg/SceVideodec uses lockstep retiring ring slots and needs no per-frame GPU pipeline stall.)
    if (lv_video_needs_gpu_sync(vid) || lv_video_needs_gpu_sync(wv_vid)) vita2d_wait_rendering_done();
    static int page_was = -1; // (the page this frame was to draw, as of the end of the last one)
    if (page_was >= 0 && screen != page_was) turn_start(page_was, screen); // (changed between the two)
    PT("the page turned");
    blur_take();
    vc_frame = NULL; // (each frame, set again by the screen that plays a video: never a closed one's)
    vita2d_start_drawing();
    // (vita2d starts every frame's vertices at the beginning of one pool, while the GPU may still be
    //  drawing the frame before from it (up to two frames are queued): its shapes came out garbled.
    //  So each frame starts in its own third of the pool, in turn: a third isn't written again until
    //  the frame drawn from it is done. A frame uses ~100 KB of the ~1.3 MB a third has.)
    if (drawn_no % 3) vita2d_pool_malloc((drawn_no % 3) * (POOL_SIZE / 3));
    grp_reset(); clip_reset();
    vita2d_clear_screen();
    PT("drawing begun");
    tally_tick();
    wm_input(); // (the Wi-Fi button's bubble, if it's up: it takes the input first)
    wc_input(); // (and the window it opens)
    nr_input(); // (and the other: from Vita to Vita)
    cl_input(); // (and what closed the app, if anything did)
    const int drawing = screen; // (the screen this frame draws)
    { GROUP_TO(turn_page()); // (a new page, on its way to its place: turns.c)
    switch (screen) {
      case S_PICK: if (!cfg.onboarded) draw_onboarding(); else draw_pick(); break;
      case S_LOCKED: draw_locked(); break;
      case S_UNLOCKING:
        draw_unlocking(!vault.untraceable || vault.has_key);
        break;
      case S_LIBRARY: draw_library(); break;
      case S_VIEWER: draw_viewer(); break;
      case S_SETTINGS: draw_settings(); break;
      case S_WEB: draw_web(); break;
      case S_SHOW: draw_show_plan(); break;
      case S_DRIVE: draw_drive(); break;
      case S_PIN: draw_pin(); break;
      case S_STATS: draw_stats(); break;
      case S_DUPES: draw_dupes(); break;
#ifdef LV_TESTKIT
      case S_TEST: draw_test_menu(); break;
#endif
      case S_WIFI: draw_wifi(); break;
      case S_CALC: draw_calc(); break;
      case S_CLEAN: draw_clean(); break;
      case S_HEALTH: draw_health(); break;
      case S_VIDEOS: draw_videos(); break;
      case S_MANGA: draw_manga(); break;
      case S_COMICS: draw_comics(); break;
      case S_BOOK: draw_book(); break;
      case S_READER: draw_reader(); break;
      case S_FAVS: draw_favs(); break;
      case S_WEBVIEW: draw_webview(); break;
      case S_COVER: draw_cover_screen(); if (in.tap) { screen = cover_return; } break;
    }
    } // (its group's)
    clip_reset();
    kind_name();
    wm_draw(); // (the Wi-Fi button's bubble, over its page)
    srs_step();
    wc_draw(); // (and the Wi-Fi check's window, over both)
    nr_draw();
    cl_draw();
    if (screen != drawing) { turn_start(drawing, screen); turn_hold(); }
    else turn_old();
    win_end(screen != drawing || page_was != drawing);
    page_was = screen;
    ob_confetti_draw(); // (the welcome page's hearts, flying on as it gives way)
    fav_pop_draw(); bursts_draw(); // (a favourite just added: its hearts)
    // the loading screen at start, fading into whatever is behind it once the vault is open
    // (with a PIN the pad comes up as the loading screen ends: the heart fades into it, once)
    if (splash_until && frame_no < splash_until + 26) {
      static int splash_over; // (the PIN pad has come: the loading screen isn't held up again)
      if (screen == S_PIN) splash_over = 1;
      if (!splash_over && frame_no >= splash_until && (screen == S_UNLOCKING || load_state == 1)) splash_until = frame_no + 1; // (still opening)
      const float u = frame_no < splash_until ? 0 : run(splash_until, 26);
      if (!u) turn_rise(); // (the vault comes up from behind it as it's gone through)
      GROUP(0, 0, 1 + 0.14f * cv_in2(u), W / 2, H / 2, 1 - cv_soft(u));
      draw_splash(screen == S_LOCKED ? "Untraceable vault" : "Opening the vault\u2026", frame_no >= splash_until);
    }
    if (screen == S_PIN) pin_was_shown = 1;
    { // (a big delete's files going, on the writer thread: how many are left, in the message pill, kept up)
      static int trash_shown;
      int left = lv_trash_left;
      if (left > 20 && (trash_shown || frame_no >= message_until)) {
        snprintf(message, sizeof message, lv_trash_good ? "Deleting the files \u00b7 %d left" : "Moving the files to the trash \u00b7 %d left", left);
        if (!trash_shown) { trash_shown = 1; message_until = frame_no + 150; message_at = now_at(); }
        else if (message_until < frame_no + 120) message_until = frame_no + 120;
      } else if (trash_shown && left <= 20) {
        trash_shown = 0;
        snprintf(message, sizeof message, "%s", lv_trash_good ? "Deleted" : "Moved to the trash");
        message_until = frame_no + 60; message_at = now_at();
      }
    }
    undo_draw();
    batt_draw();
    cel_draw();
    message_draw();
    ev_watch();
    if (beat_at && run(beat_at, 64) < 1) { // (a heart given: the screen beats pink twice, lub-dub)
      const float u = run(beat_at, 64), b = fmaxf(cv_bump(cv_part(u, 0, 0.2f)), 0.8f * cv_bump(cv_part(u, 0.27f, 0.5f))) * (1 - u * 0.5f);
      SOFT(1);
      vita2d_draw_rectangle(0, 0, W, H, RGBA(255, 70, 140, (int)(95 * b)));
      heart(W / 2, H / 2, 40 + 30 * b, RGBA(255, 120, 170, (int)(170 * b)));
    } else beat_at = 0;
    rear_sign_draw();
    ev_sign_draw();
#ifdef LV_DEBUG
    if (ink_us > 2000 || (ink_fresh > 5 && frame_no > splash_until)) LOG("pn   %d letters drawn %.1fms:%s\n", ink_fresh, ink_us / 1000.0, ink_new);
    ink_us = 0; ink_fresh = 0; ink_new[0] = 0;
#endif
    PT("the screen");
    if (screen != S_CALC && screen != S_COVER) draw_touch_lock();
#ifdef LV_DEBUG
    // (debug builds: how long each frame's work took, per screen, written to the log every 5 s)
    {
      static uint64_t sum, worst, plain;
      static unsigned n, nplain, slow, last_screen = 999, pool_min = 0xFFFFFFFFu;
      unsigned pf = vita2d_pool_free_space();
      if (pf < pool_min) pool_min = pf;
      uint64_t dt = sceKernelGetProcessTimeWide() - perf_t0;
      if ((unsigned)screen != last_screen || n >= 300) {
        if (n && last_screen != 999) {
          struct mallinfo mi = mallinfo(); // (the heap: in use now, and the most it has grown to)
          LOG("perf screen=%u frames=%u avg=%.2fms worst=%.2fms over16ms=%u heap=%.1fMB arena=%.1fMB pool_free_min=%uKB plain=%.2fms\n", last_screen, n, sum / 1000.0 / n, worst / 1000.0, slow,
              mi.uordblks / 1048576.0, mi.arena / 1048576.0, pool_min / 1024, nplain ? plain / 1000.0 / nplain : 0);
          const unsigned nm = n > nplain ? n - nplain : 1;
          LOG("gpu screen=%u draws=%.0f/%u covered=%.1f/%.1f screens (average/most a frame)\n", last_screen, (double)gpu_sum.draws / nm, gpu_most.draws, gpu_sum.px / nm / (W * H), gpu_most.px / (W * H));
          pn_tell(nm);
        }
        if ((unsigned)screen != last_screen) {
          // (what's held as each screen is left: the heap, and main and video memory outside it, so a
          //  screen's leftovers show as the next one starts)
          struct mallinfo mi = mallinfo();
          int fu = 0, fc = 0;
          mem_free(&fu, &fc);
          LOG("res %u->%u heap=%.1fMB user_free=%.1fMB cdram_free=%.1fMB %s\n", last_screen, (unsigned)screen, mi.uordblks / 1048576.0,
              fu / 1048576.0, fc / 1048576.0, res_extra());
        }
        pool_min = 0xFFFFFFFFu; gpu_sum = gpu_most = (Gpu){0, 0}; pn_tell(0);
        sum = worst = plain = 0; n = nplain = slow = 0; last_screen = (unsigned)screen;
      }
      sum += dt; n++;
      if (!marks_on) { plain += dt; nplain++; }
      gpu_sum.draws += gpu_now.draws; gpu_sum.px += gpu_now.px;
      if (gpu_now.draws > gpu_most.draws) gpu_most.draws = gpu_now.draws;
      if (gpu_now.px > gpu_most.px) gpu_most.px = gpu_now.px;
      gpu_now = (Gpu){0, 0};
      if (dt > worst) worst = dt;
      if (dt > 16600) slow++;
    }
#endif
#ifdef LV_TESTKIT
    tk_frame_end((sceKernelGetProcessTimeWide() - frame_t0) / 1000.0f, frame_len_ms);
#endif
    scr_stamp(big_tex); scr_stamp(fade_tex); scr_stamp(wv_tex); scr_stamp(vfine.t); scr_stamp(wfine.t); // (drawn, or may have been: not written over for two frames)
    vita2d_end_drawing();
    PT("drawing ended");
    loops_run(); // (the videos that move on their cards: what's next for them)
    PT("the cards' videos");
    vita2d_common_dialog_update();
    lv_draw_ends();
    // (sixty a second, always. Only with the battery saver on, and nothing pressed or touched for three quarters of a second,
    //  nothing playing and nothing in the picture moving but what floats or breathes for ever, is the same one drawn every
    //  other beat, half the work and half the power; the moment anything moves it's every beat again. It was so without the
    //  saver too, after two seconds: a page that nobody touched was at thirty)
    {
      int playing = vid || wv_vid || wv_gif || slideshow || fade_tex || (drive.state == DRV_SYNCING && !drive.quiet) || ime_open
                    || fabsf(in.lx) > 0.1f || fabsf(in.ly) > 0.1f || fabsf(in.rx) > 0.1f || in.back_on; // (a stick held, or the rear pad: moving)
      idle_beat = eco_on && !playing && still_frames > 45 && live_no != drawn_no;
      if (idle_beat) sceDisplayWaitVblankStartCB();
    }
    sceDisplayWaitVblankStartCB(); // (the frame's wait, letting callbacks run: vita2d's own is off)
    lv_video_vsync_us = (int64_t)sceKernelGetProcessTimeWide(); // (the video's frames timed by this beat)
    lv_draw_begins(); // (from here to the next wait: core/threads.c sees to it that no job holds it up)
    vita2d_swap_buffers();

    // the vault opens on its own thread (start_load); its end is picked up here
    if (screen == S_UNLOCKING) {
      const int ls = flag_get(load_state); // (and with it what was read)
      if (ls == 0) start_load(vault.untraceable && !vault.has_key);
      else if (ls == 4 || ls == 5) {
        say(ls == 4 ? "That password isn't right" : "The vault's password check is missing");
        if (ls == 4) locked_bad = now_at();
        load_state = 0;
        screen = S_LOCKED;
      } else if (ls == 2 || ls == 3) finish_open();
    }
    dur_fill_tick();
    if (edits_at && frame_no - edits_at > 150 && lsheet == LS_NONE && (still || frame_no - edits_at > 60 * 60)) save_edits_now();
    // the slideshow session's clock, and the sleep timer
    if (loaded_vault && show_tick(screen == S_VIEWER && slideshow)) {
      slideshow = 0;
      if (vid) lv_video_pause(vid, 1);
      sfx(SFX_CLOSE);
      say("Sleep timer: the slideshow has stopped");
    }
    static unsigned cfg_tick;
    if ((screen == S_WEB || screen == S_WEBVIEW) && ++cfg_tick % 600 == 0) cfg_save();
    // views reach the card now and then while looking (and always when leaving the full view)
    // (views.csv: every two minutes while it has changed, not every thirty seconds; and when the
    //  viewer closes, a vault is left or the app is put away)
    if (loaded_vault && vault.views_dirty && ++idle_save > 60 * 120 && (still || idle_save > 60 * 600)) { views_save_async(); idle_save = 0; }
    if (((cfg_dirty_at && frame_no - cfg_dirty_at > 60) || (show_dirty_at && frame_no - show_dirty_at > 60)) && (still || frame_no - (cfg_dirty_at ? cfg_dirty_at : show_dirty_at) > 60 * 20)) flush_settings();
    saver_watch();
  }
  return 0;
}
