// The copies kept on the card: made room for, and those of older versions let go.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// (the Library's cards and the Browser's previews (CARDS, PREVIEWS: pictures.c); a while after a vault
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
static void *keeper_main(void *arg) {
  (void)arg;
  sceKernelDelayThread(25 * 1000000); // (after the opening's own work)
  int gone = lv_keep_trim(&PREVIEWS, keeper_rest) + lv_keep_trim(&CARDS, keeper_rest);
  (void)gone;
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
  if (load_state != 2) { say(why ? why : "The vault could not be opened"); screen = S_PICK; load_state = 0; return; }
  load_state = 0;
  pthread_mutex_lock(&mx);
  free(tstate);
  tstate = calloc(vault.n + 1, 1);
  free(slot_of);
  slot_of = malloc((vault.n + 1) * sizeof *slot_of);
  free(tsize_h); free(tfine);
  tsize_h = calloc(vault.n + 1, sizeof *tsize_h);
  tfine = calloc(vault.n + 1, 1);
  if (!tstate || !slot_of || !tsize_h || !tfine) {
    pthread_mutex_unlock(&mx);
    say("Not enough memory for this vault");
    pthread_mutex_lock(&vmx);
    lv_vault_free(&vault);
    pthread_mutex_unlock(&vmx);
    screen = S_PICK;
    return;
  }
  for (int i = 0; i <= vault.n; i++) slot_of[i] = -1;
  item_keys(0);
  loaded_vault = 1;
  pthread_mutex_unlock(&mx);
  tray_forget(&lib_tray);
  snprintf(cache_dir, sizeof cache_dir, DATA "/cache/%08lx", fnv(vault.root));
  sceIoMkdir(DATA "/cache", 0777);
  sceIoMkdir(cache_dir, 0777);
  tint_load(cache_dir);
  keeper_start();
  apply_theme();
  cat = -1;
  query[0] = 0;
  refilter();
  show_opened();
  // (the Browser's threads start when it's first opened, not with the vault)
  scroll = scroll_v = 0;
  sel = 0;
  la_update_stats();
  screen = S_LIBRARY;
}
