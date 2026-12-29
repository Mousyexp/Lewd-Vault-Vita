// The app's own little files (sources added, searches, what was watched and read), kept in memory.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// A thread reads them all as the app starts, and whoever asks gets them from memory: a file costs the card 5 to 30 ms,
// more while a download's being written, and the page that wanted one stood still for it. What's saved (file_save) is
// here at once, and on the card when the writer gets to it.
typedef struct { const char *name; char *text; int st; } Kept; // (in DATA; st: 0 not read yet, 1 being read, 2 here (text NULL: there's no such file))
static Kept kept[] = {
  {"video_sources.txt"}, {"web_sites.txt"}, {"favorites.tsv"}, {"web_resume.tsv"}, {"web_recent.txt"}, {"web_marks.txt"}, {"web_hidden.txt"},
  {"web_keys.txt"}, {"site_prefs.txt"}, {"source_status.txt"}, {"vb_hidden.txt"}, {"comic_progress.tsv"}, {"book_modes.tsv"}, {"filters.txt"},
  {"own_tags.txt"}, {"convert_keys.txt"}, {"debrid_keys.txt"}, {"tmdb_key.txt"}, {"slideshow_presets.txt"}, {"vault_looks.txt"}, {"episode_sources.txt"}, {"episode_favs.tsv"}, {"episode_hidden.txt"}, {"watching.tsv"}, {"episode_stills.tsv"},
  {"comic_sources.txt"}, {"comic_favs.tsv"}, {"comic_hidden.txt"}, {"comics_open.txt"},
};
enum { NKEPT = sizeof kept / sizeof *kept };
static pthread_mutex_t kfmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t kfcv = PTHREAD_COND_INITIALIZER;
static volatile int kept_all; // (1: every one of them is here)
static Kept *kept_of(const char *path) {
  const size_t l = strlen(DATA "/");
  if (!strncmp(path, DATA "/", l)) for (int k = 0; k < NKEPT; k++) if (!strcmp(kept[k].name, path + l)) return &kept[k];
  return NULL;
}
static void kept_read(Kept *k) { // (under the lock, let go of while the card's read)
  while (k->st == 1) pthread_cond_wait(&kfcv, &kfmx);
  if (k->st == 2) return;
  k->st = 1;
  pthread_mutex_unlock(&kfmx);
  char p[96];
  snprintf(p, sizeof p, DATA "/%s", k->name);
  char *t = file_text(p);
  if (!t) { lv_write_mend(p); t = file_text(p); } // (not there: never written, or a write of it was cut short)
  pthread_mutex_lock(&kfmx);
  if (k->st == 1) { k->text = t; k->st = 2; } else free(t); // (saved meanwhile: that's newer)
  pthread_cond_broadcast(&kfcv);
}
// (its text as it is now: malloc'd, or NULL when there's no such file)
static char *kept_text(const char *path) {
  Kept *k = kept_of(path);
  if (!k) return file_text(path);
  pthread_mutex_lock(&kfmx);
  kept_read(k);
  char *t = k->text ? strdup(k->text) : NULL;
  pthread_mutex_unlock(&kfmx);
  return t;
}
static void kept_put(const char *path, const char *text) {
  Kept *k = kept_of(path);
  if (!k) return;
  char *t = strdup(text);
  pthread_mutex_lock(&kfmx);
  free(k->text);
  k->text = t; k->st = t ? 2 : 0; // (no memory for it: from the card, when it's next asked for)
  pthread_cond_broadcast(&kfcv);
  pthread_mutex_unlock(&kfmx);
}
// One gone through line by line, as fgets would (lines_end when done; one that isn't there has none)
typedef struct { char *text, *at; } Lines;
static Lines kept_lines(const char *path) { char *t = kept_text(path); return (Lines){t, t}; }
static int line_next(Lines *l, char *o, size_t cap) {
  size_t n = 0;
  while (l->at && *l->at && n + 1 < cap) if ((o[n++] = *l->at++) == '\n') break;
  o[n] = 0;
  return n > 0;
}
static void lines_end(Lines *l) { free(l->text); l->text = l->at = NULL; }
static void *kept_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  ink_ahead();
  for (int k = 0; k < NKEPT; k++) { pthread_mutex_lock(&kfmx); kept_read(&kept[k]); pthread_mutex_unlock(&kfmx); }
  flag_set(kept_all, 1);
  return NULL;
}
static void kept_start(void) { aside(kept_main, NULL, 48); }
// The card looked at once after a sleep: an SD2Vita can take a moment to come back, or not come back. It's said then,
// before a change fails to be written unexplained
static struct { volatile int st; char root[512]; } card_look; // (st: 1 being asked, 2 it answers, 3 it doesn't)
static void *card_look_main(void *arg) {
  (void)arg;
  SceIoStat st;
  flag_set(card_look.st, sceIoGetstat(card_look.root, &st) < 0 ? 3 : 2);
  return NULL;
}
static void card_ask(const char *root) {
  if (card_look.st) return;
  snprintf(card_look.root, sizeof card_look.root, "%s", root);
  card_look.st = 1;
  if (!aside(card_look_main, NULL, 16)) card_look.st = 0;
}
static void card_said(void) { // (each frame)
  if (card_look.st < 2) return;
  if (flag_get(card_look.st) == 3) say("The memory card isn't answering after the sleep: changes can't be saved until it's back");
  card_look.st = 0;
}
