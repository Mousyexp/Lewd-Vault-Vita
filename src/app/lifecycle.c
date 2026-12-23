// Suspend and resume, settings flushed, the Library grown by a save.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static void flush_settings(void) {
  pthread_mutex_lock(&settings_mx);
  if (cfg_dirty_at) cfg_write();
  if (show_dirty_at) show_write();
  prog_flush(1);
  pthread_mutex_unlock(&settings_mx);
}
static int power_cb(int notify_id, int count, int arg, void *user) {
  if (arg & (SCE_POWER_CB_SYSTEM_RESUME | SCE_POWER_CB_APP_RESUME)) woke = 1;
  // the PS button, or the app or the system about to be suspended: what's unsaved written at once,
  // and the main loop pauses the videos and saves the rest (it may still run a few frames)
  if (arg & (SCE_POWER_CB_BUTTON_PS_PRESS | SCE_POWER_CB_APP_SUSPEND | SCE_POWER_CB_SYSTEM_SUSPEND)) {
    flush_settings();
    saver_flush(); // (the queued files on the card before the app can be closed)
    going_away = 1;
  }
  return 0;
}
static int power_main(SceSize args, void *argp) {
  SceUID cb = sceKernelCreateCallback("lv_power", 0, power_cb, NULL);
  scePowerRegisterCallback(cb);
  for (;;) sceKernelDelayThreadCB(1000000);
  return 0;
}

// The vault got an item (a save from the Browser): the Library's per-item arrays grow with it.
static void library_grew(int before) {
  if (screen != S_LIBRARY && vault.n > before) lib_new += vault.n - before;
  pthread_mutex_lock(&mx);
  signed char *t = realloc(tstate, vault.n + 1);
  short *so = realloc(slot_of, (vault.n + 1) * sizeof *so);
  unsigned short *zh = realloc(tsize_h, (vault.n + 1) * sizeof *zh);
  unsigned char *fi = realloc(tfine, vault.n + 1);
  if (t) tstate = t;
  if (so) slot_of = so;
  if (zh) tsize_h = zh;
  if (fi) tfine = fi;
  if (t && so) for (int i = before; i <= vault.n; i++) { tstate[i] = 0; slot_of[i] = -1; }
  if (zh && fi) for (int i = before; i <= vault.n; i++) tsize_h[i] = tfine[i] = 0;
  item_keys(before);
  pthread_mutex_unlock(&mx);
  if (picked) { unsigned char *pk = realloc(picked, vault.n + 64); if (pk) { picked = pk; memset(picked + before, 0, vault.n + 64 - before); } }
  // (filtered and sorted again once at the next frame, not for each item: a chapter or a Wi-Fi
  //  batch adds dozens in a row)
  refilter_wanted = 1;
  if (vault.index_dirty && !edits_at) edited_plain(); // (index.csv was written over its new rows meanwhile: again, soon)
  if (vault.n > before) { lib_pop_item = vault.n - 1; lib_pop_at = 0; } // (the newest: a bounce when it's next seen in the grid)
}
