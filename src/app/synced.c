// A sync with Google Drive (core/drive_sync.c) while the app goes on: what the sync asks of it (LvHost, core/lists_card.h).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// The sync has a thread of its own, and the vault may be open, played from, edited and saved into meanwhile, or be closed
// under it. An open vault is the drawing thread's: the sync hands over its changes as steps, and those are made here, a
// few milliseconds a frame (synced_tick); what follows from them in the Library, the full view and the rest is done right
// after. What's on the card is the writer's (writer.c): nobody writes a list of the vault's while the sync holds them (ixmx).

static char dh_root[600]; // (the vault that's synced: set before the sync begins, its thread's to read)
static pthread_mutex_t dh_jmx = PTHREAD_MUTEX_INITIALIZER; // (the step. Before vmx, never after)
static pthread_cond_t dh_jcv = PTHREAD_COND_INITIALIZER;
static int (*volatile dh_f)(void *a, LvVault *v);
static void *dh_a;
static int dh_r, dh_begun;
static volatile unsigned dh_beat; // (the drawing thread is there)

// ---------- on the sync's thread ----------
static int dh_in_memory(void) { return vault.nhead && !strcmp(vault.root, dh_root); } // (vmx held)
static int dh_unwritten(void) { // (closed just now, and what it had still on its way to the card)
  pthread_mutex_lock(&smx);
  int w = saver_busy && !strcmp(saver_root, dh_root);
  for (int k = 0; k < nsjobs; k++) w |= !strcmp(sjobs[k].root, dh_root);
  pthread_mutex_unlock(&smx);
  return w;
}
static int dh_hold(void *u, int on) {
  (void)u;
  while (on) {
    pthread_mutex_lock(&ixmx); // (a vault is read, and every list written, with this held)
    pthread_mutex_lock(&vmx);
    const int open = dh_in_memory();
    pthread_mutex_unlock(&vmx);
    if (open || !dh_unwritten()) return open;
    pthread_mutex_unlock(&ixmx);
    sceKernelDelayThread(20 * 1000);
  }
  pthread_mutex_unlock(&ixmx);
  return 0;
}
static int dh_step(void *u, int (*f)(void *a, LvVault *v), void *a) {
  (void)u;
  int still = 0;
  pthread_mutex_lock(&dh_jmx);
  unsigned beat = dh_beat;
  dh_a = a; dh_r = 1; dh_begun = 0; dh_f = f;
  while (dh_f) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    if ((until.tv_nsec += 200 * 1000 * 1000) >= 1000 * 1000 * 1000) { until.tv_nsec -= 1000 * 1000 * 1000; until.tv_sec++; }
    pthread_cond_timedwait(&dh_jcv, &dh_jmx, &until);
    if (!dh_f) break;
    if (dh_beat != beat) { beat = dh_beat; still = 0; } else still++;
    int open = 1;
    if (lock_now(&vmx)) { open = dh_in_memory(); pthread_mutex_unlock(&vmx); }
    // (closed, and the drawing thread may be waiting for what the sync holds; stopped before it's begun; nobody there for 20 seconds)
    if (!open || still > 100 || (!dh_begun && drive_stopping())) { dh_r = open ? -1 : 1; dh_f = NULL; }
  }
  const int r = dh_r;
  pthread_mutex_unlock(&dh_jmx);
  return r;
}
enum { DH_SHRANK = 1, DH_SAVE = 2, DH_PLACES = 4, DH_THEME = 8, DH_AGAIN = 16 };
static int dh_after; // (the drawing thread's: what a step has left to be done)
static int dh_saves(void *a, LvVault *v) { (void)a; (void)v; dh_after |= DH_SAVE; return 1; }
static int dh_flush(void *u) {
  if (dh_step(u, dh_saves, NULL) < 0) return -1;
  while (!saver_idle()) { // (thousands of files on their way to the trash take their time)
    if (drive_stopping()) return -1;
    saver_wait(1);
  }
  return __atomic_load_n(&unwritten, __ATOMIC_ACQUIRE) ? -1 : 0;
}
static int dh_in_use(void *u, const char *path) { // (the video that's open. Any other file that's being read is let go of in a moment)
  (void)u;
  pthread_mutex_lock(&vmx);
  const int i = vid_item;
  const int is = i >= 0 && i < vault.n && vault.items[i].path && !strcmp(vault.items[i].path, path);
  pthread_mutex_unlock(&vmx);
  return is;
}

// ---------- on the drawing thread, within a step (vmx held) ----------
static int dh_room(void *u, int n) { (void)u; return item_room(n + 1); }
static void dh_news(void *u, int what, int i, const char *was) {
  (void)u;
  switch (what) {
    case LV_GREW: library_grew(i); break;
    case LV_SHRANK: dh_after |= DH_SHRANK; break; // (at once: nothing else is done to the vault before)
    case LV_NUMBERED: {
      const int k = resume_find(was);
      if (k >= 0) { snprintf(resumes[k].id, sizeof resumes[k].id, "%s", vault.items[i].id); resume_dirty = 1; }
      pthread_mutex_lock(&mx);
      if (tstate[i] == 1 || tstate[i] == 3) tstate[i] = 0; // (its thumbnail has another name)
      pthread_mutex_unlock(&mx);
      break;
    }
    case LV_CAME:
      pthread_mutex_lock(&mx);
      for (int k = i < 0 ? 0 : i; k < vault.n && (i < 0 || k == i); k++) if (tstate[k] == 3) tstate[k] = 0;
      pthread_mutex_unlock(&mx);
      if (i >= 0 && loop_what(item_key(i)) == 2) loop_note(item_key(i), 0);
      if (screen == S_VIEWER && vk < nshown && (i < 0 || shown[vk] == i)) dh_after |= DH_AGAIN;
      break;
    case LV_CHANGED: edited(); refilter_wanted = 1; break;
  }
}
// Where videos were left: a later word than ours counts; 0 seconds, it was watched to the end there
static void dh_places(const char *text) {
  Json j;
  if (json_parse(&j, text, strlen(text)) != 0) return;
  if (j.n && j.t[0].type == J_OBJ && j.t[0].size > 0)
    for (int v = json_at(&j, 0, 0); v > 0; v = json_next(&j, 0, v)) {
      if (j.t[v].type != J_OBJ) continue;
      char id[sizeof resumes->id];
      json_str(&j, v - 1, id, sizeof id);
      const int t = (int)json_gn(&j, v, "t");
      const double at = json_gn(&j, v, "at");
      int k = resume_find(id);
      if (!id[0] || (k >= 0 && resumes[k].at > at)) continue;
      resume_put(id, t, at);
      k = resume_find(id);
      if (t > 0 && k >= 0 && resumes[k].at != at) { resumes[k].at = at; resume_dirty = 1; }
    }
  json_free(&j);
  dh_after |= DH_PLACES;
}
static void dh_brought(void *u, const char *rel, const char *text) {
  (void)u;
  if (!text) return;
  if (!strcmp(rel, LV_RESUME)) dh_places(text);
  else if (lv_vault_told(&vault, rel, text)) dh_after |= DH_THEME;
}

// ---------- after a step ----------
// Items gone from under the Library and the full view: what's shown stays what it is, and the one looked at makes way for the next
static void dh_shrank(void) {
  const int k0 = vk, viewing = screen == S_VIEWER || (screen == S_PIN && pin_return == S_VIEWER);
  const uintptr_t sees = vk >= 0 && vk < nshown && shown[vk] < tkeys ? tkey[shown[vk]] : 0, chosen = sel >= 0 && sel < nshown && shown[sel] < tkeys ? tkey[shown[sel]] : 0;
  library_shrank();
  int at = -1;
  for (int k = 0; k < nshown; k++) {
    const uintptr_t key = item_key(shown[k]);
    if (key == sees) at = k;
    if (key == chosen) sel = k;
  }
  page_rest(&lmove);
  if (at >= 0) { vk = at; return; }
  vk = nshown ? (k0 < nshown ? k0 : nshown - 1) : 0;
  if (!viewing) return;
  view_started = 0; // (not counted for the next one)
  details = 0;
  if (!nshown) {
    stop_video();
    slideshow = 0;
    if (screen == S_VIEWER) screen = S_LIBRARY; else pin_return = S_LIBRARY;
  } else if (screen == S_VIEWER) show_item(vk);
  else { stop_video(); slideshow = 0; pin_return = S_LIBRARY; }
  if (screen != S_PIN) say("It was deleted on another device");
}
static void dh_settle(void) {
  const int a = dh_after;
  dh_after = 0;
  if (a & DH_SHRANK) dh_shrank();
  if (a & DH_PLACES) { resume_marks(); refilter_wanted = 1; }
  if (a & DH_THEME) apply_theme();
  if ((a & DH_AGAIN) && screen == S_VIEWER && vk < nshown && !vid) { // (its file wasn't here yet)
    const LvItem *it = &vault.items[shown[vk]];
    if (big_failed) ask_big(shown[vk]);
    if (it->path && (is_video(it) || is_gif(it)) && vopen_fail_gen == vopen_gen) show_item(vk);
  }
  if (a & DH_SAVE) { save_edits_now(); views_save_async(); resume_marks(); resume_save(); }
}
static int synced_pours(void) { return dh_f != NULL; } // (a sync is changing the vault right now)
// Each frame, before anything's drawn: the step that's asked for, three milliseconds of it
static void synced_tick(void) {
  static unsigned flying;
  dh_beat++;
  if (!dh_f || !lock_now(&dh_jmx)) return;
  // (not while a delete can be taken back, or it's just being opened; a picture on its way out of its card or home comes first)
  if (!lfly.phase) flying = frame_no;
  if (dh_f && loaded_vault && !load_state && !undo.tr && (!lfly.phase || frame_no - flying > 120)) {
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    while (dh_f && sceKernelGetProcessTimeWide() - t0 < 3000 && lock_now(&vmx)) {
      const int open = dh_in_memory(), r = open ? dh_f(dh_a, &vault) : 1;
      dh_begun = 1;
      pthread_mutex_unlock(&vmx);
      dh_settle();
      if (r) { dh_r = !open; dh_f = NULL; pthread_cond_signal(&dh_jcv); }
    }
  }
  if (dh_f) live(); // (more of it: the next frame soon)
  pthread_mutex_unlock(&dh_jmx);
}
static const LvHost DH = {NULL, dh_hold, dh_flush, dh_step, dh_room, dh_news, dh_brought, dh_in_use};

// The vault at root with the folder in Drive (DRIVE_MAKE, DRIVE_SURE, DRIVE_QUIET)
static void sync_begin(const char *root, const char *folder, int flags) {
  if (drive.state == DRV_SYNCING || drive.state == DRV_CODE) return;
  snprintf(dh_root, sizeof dh_root, "%s", root);
  drive_host = &DH;
  drive_sync(root, folder, flags, loaded_vault && !strcmp(vault.root, root) ? lv_key(&vault) : NULL);
}
// What else goes by an item's number (library_shrank, mx held): to[] has where each of n0 is now, -1 gone; NULL: not known
static void items_moved(const int *to, int n0) {
  #define MOVED(i) (to && (i) >= 0 && (i) < n0 ? to[i] : -1)
  vid_item = MOVED(vid_item);
  if (lp_item >= 0 && (lp_item = MOVED(lp_item)) < 0) lp_item = -2; // (gone: another than whichever comes next, so that its preview goes)
  lp_old_item = MOVED(lp_old_item);
  quick_item = MOVED(quick_item);
  locate_item = MOVED(locate_item);
  from_cover.item = MOVED(from_cover.item); lc_out.item = MOVED(lc_out.item);
  lc_in.item = MOVED(lc_in.item); lc_pre = MOVED(lc_pre);
  for (int k = 0; k < PG_KEPT; k++) lc_cache[k].item = MOVED(lc_cache[k].item);
  for (int k = 0; k < 8; k++) lc_bad[k] = MOVED(lc_bad[k] - 1) + 1;
  if (lmove.whose > 0) lmove.whose = MOVED(lmove.whose - 1) + 1;
  ss.qn = 0; ss_pre_k = ss_pre_for = -1; // (places in what's shown: picked anew)
  clean_moved(to, n0);
  #undef MOVED
}
