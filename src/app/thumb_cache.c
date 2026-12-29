// The copies kept on the card: made room for, and those of older versions let go.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// (the Browser's previews, and the Library's cards as they were kept before the shelf (PREVIEWS, CARDS: pictures.c); other vaults'
//  shelves too (core/shelf.h; the open one's keeps itself in bounds); a while after a vault
//  opens, a thread of its own goes through them, a little at a time and never while a video's open
//  (core/card.h). Nothing waits for it: one it took is made, or fetched, again the next time it's wanted)
static void keeper_rest(int ms) {
  card_rest(ms);
  for (int k = 0; k < 40; k++) { // (cards on their way to the screen go first)
    pthread_mutex_lock(&mx);
    int busy = nwant > 0;
    pthread_mutex_unlock(&mx);
    if (!busy) break;
    sceKernelDelayThread(50 * 1000);
  }
}
// The copies as they were kept before the shelf: put on it as they're met; three weeks on, those that nobody met go
static void cards_let_go(void) {
  if (!cards_old) return;
  const long now = (long)(time(NULL) / 86400);
  long since = 0;
  FILE *f = fopen(SHELF_DIR "/since.txt", "r");
  if (f) { if (fscanf(f, "%ld", &since) != 1) since = 0; fclose(f); }
  if (since <= 0) { if ((f = fopen(SHELF_DIR "/since.txt", "w"))) { fprintf(f, "%ld\n", now); fclose(f); } }
  else if (now - since > 21 || now < since) { lv_card_empty(CARDS.dir, NULL, keeper_rest); cards_old = 0; }
}
// (the shelves of the vaults that aren't open: half as much as one's most for all of them, the biggest going first)
static void shelves_trim(void) {
  char mine[32];
  snprintf(mine, sizeof mine, "%08lx", fnv(cfg.vault));
  for (int go = 0; go < 16; go++) {
    char most[300] = ""; int64_t all = 0, top = 0;
    DIR *d = opendir(SHELF_DIR);
    for (struct dirent *e; d && (e = readdir(d)); ) {
      char p[300];
      if (e->d_name[0] == '.' || strlen(e->d_name) != 8 || !strcmp(e->d_name, mine)) continue;
      snprintf(p, sizeof p, SHELF_DIR "/%.16s", e->d_name);
      const int64_t n = lv_card_bytes(p, keeper_rest);
      all += n;
      if (n > top) { top = n; snprintf(most, sizeof most, "%s", p); }
    }
    if (d) closedir(d);
    if (all <= SHELF_MOST / 2 || !most[0]) return;
    lv_card_empty(most, NULL, keeper_rest);
  }
}
static void *keeper_main(void *arg) {
  (void)arg;
  sceKernelDelayThread(25 * 1000000); // (after the opening's own work)
  la_strip_gone();
  int gone = lv_keep_trim(&READY, keeper_rest) + lv_keep_trim(&PREVIEWS, keeper_rest) + lv_keep_trim(&CARDS, keeper_rest) + lv_keep_trim(&LOOPS, keeper_rest) + lv_keep_trim(&WLOOPS, keeper_rest) + lv_keep_trim(&STRIPS, keeper_rest) + lv_keep_trim(&(LvKeep){DATA "/loops5", 8, 0}, keeper_rest) + lv_keep_trim(&(LvKeep){DATA "/loops", 32, 0}, keeper_rest);
  (void)gone;
  cards_let_go(); shelves_trim();
  LOG("the copies kept: %d of the oldest let go\n", gone);
  lv_card_empty(DATA "/cache", "tints.txt", keeper_rest); // (older versions', thousands in a folder; the colours stay)
  return NULL;
}
static void keeper_start(void) {
  static int started; // (once a run: they only grow by what this run makes)
  if (started) return;
  started = 1;
  pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 48 * 1024);
  if (pthread_create(&t, &at, keeper_main, NULL) == 0) pthread_detach(t);
  pthread_attr_destroy(&at);
}
static void finish_open(void) {
  const char *why = load_why;
  if (load_state != 2) { sfx(SFX_ERROR); say(why ? why : "The vault could not be opened"); screen = S_PICK; load_state = 0; find_vaults_soon(0); return; }
  load_state = 0;
  if (load_new) { load_new = 0; say("Your vault is ready: save things into it from the Browser and Comics"); find_vaults_soon(0); }
  pthread_mutex_lock(&mx);
  item_lists_free();
  pthread_mutex_unlock(&mx);
  if (!item_room(vault.n + 1)) {
    say("Not enough memory for this vault");
    pthread_mutex_lock(&vmx);
    lv_vault_free(&vault);
    pthread_mutex_unlock(&vmx);
    screen = S_PICK;
    return;
  }
  pthread_mutex_lock(&mx);
  item_keys(0);
  loaded_vault = 1;
  pthread_mutex_unlock(&mx);
  tray_forget(&lib_tray);
  keeper_start();
  apply_theme();
  cat = -1;
  query[0] = 0;
  refilter();
  show_opened();
  // (the Browser's threads start when it's first opened, not with the vault)
  scroll = scroll_v = 0;
  sel = 0;
  screen = S_LIBRARY;
}
