// Suspend and resume, settings flushed, the Library grown by a save.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static void flush_settings(void) {
  pthread_mutex_lock(&settings_mx);
  if (loads_moved() | (cfg_dirty_at != 0)) cfg_write();
  if (show_dirty_at) show_write();
  prog_flush(1);
  pthread_mutex_unlock(&settings_mx);
}
static int power_cb(int notify_id, int count, int arg, void *user) {
  if (arg & (SCE_POWER_CB_SYSTEM_RESUME | SCE_POWER_CB_APP_RESUME)) woke = 1;
  // the PS button, or the app or the system about to be suspended: the main loop writes what's unsaved at once and
  // pauses the videos. One that hangs, or no longer runs: the settings at least, from here
  if (arg & (SCE_POWER_CB_BUTTON_PS_PRESS | SCE_POWER_CB_APP_SUSPEND | SCE_POWER_CB_SYSTEM_SUSPEND)) {
    const int before = put_away;
    going_away = 1;
    for (int k = 0; k < 60 && put_away == before; k++) sceKernelDelayThread(10 * 1000);
    if (put_away == before) flush_settings();
    saver_flush(); // (the queued files on the card before the app can be closed)
  }
  return 0;
}
static int power_main(SceSize args, void *argp) {
  SceUID cb = sceKernelCreateCallback("lv_power", 0, power_cb, NULL);
  scePowerRegisterCallback(cb);
  for (;;) sceKernelDelayThreadCB(1000000);
  return 0;
}

// The vault got an item (a save from the Browser): the Library's lists have room for it already (item_room)
static void library_grew(int before) {
  if (screen != S_LIBRARY && vault.n > before) lib_new += vault.n - before;
  pthread_mutex_lock(&mx);
  for (int i = before; i <= vault.n; i++) { tstate[i] = 0; slot_of[i] = -1; tsize_h[i] = 0; tfine[i] = 0; }
  item_keys(before);
  pthread_mutex_unlock(&mx);
  for (int i = before; i < vault.n; i++) loop_newcomer(i); // (their moving previews are made now, not when they're first seen)
  if (picked) memset(picked + before, 0, vault.n + 1 - before);
  // (filtered and sorted again once at the next frame, not for each item: a chapter or a Wi-Fi
  //  batch adds dozens in a row)
  refilter_wanted = 1;
  if (vault.index_dirty && !edits_at) edited(); // (something not on the card yet that nobody has asked for: soon)
  if (vault.n > before) { lib_pop_item = vault.n - 1; lib_pop_at = 0; } // (the newest: a bounce when it's next seen in the grid)
}
// Each frame: what couldn't be written said, once in a while, and tried again: after 2 seconds, 4, 8 ... a minute.
static void saver_watch(void) {
  static int goes; static unsigned again, told; // (tries one after another; when the next is; when it was last said)
  const int m = misses ? __atomic_exchange_n(&misses, 0, __ATOMIC_ACQ_REL) : 0;
  if (m & MISS_UNREAD) { sfx(SFX_ERROR); say("Not saved: that file couldn't be read as the app started. Close the app and open it again"); }
  if (m & ~MISS_UNREAD) {
    if (loaded_vault && missed_in == vault_no) { // (its lists: made anew)
      if (m & MISS_INDEX) vault.index_dirty = 1;
      if (m & MISS_VIEWS) vault.views_dirty = 1;
    }
    if (!goes || frame_no - told > 60 * 60 * 5) { told = frame_no; sfx(SFX_ERROR); say("The changes couldn't be written to the card. They're tried again"); }
    again = frame_no + 60u * (goes < 5 ? 2u << goes : 60u);
    goes++;
  } else if (goes && (int)(frame_no - again) >= 0 && saver_idle()) {
    if (!unwritten) { goes = 0; return; } // (all there)
    again = frame_no + 60 * 60;
    if (unwritten & MISS_FILE) { SaveJob j = {.name = {JOB_AGAIN}}; job_put(&j); }
    if (!loaded_vault || missed_in != vault_no) __atomic_fetch_and(&unwritten, MISS_FILE, __ATOMIC_ACQ_REL); // (that vault's closed: its lists went with it)
    else { save_edits_now(); views_save_async(); }
  }
}
