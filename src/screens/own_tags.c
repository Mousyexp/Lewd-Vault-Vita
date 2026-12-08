// After a save: finding it in the Library, and your own tags (kept for the save page).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// The Browser's saved picture, shown in the Library: everything shown again (no search, All), it chosen
static void lib_locate(const char *page) {
  if (!page || !page[0]) return;
  int it = -1;
  for (int i = 0; i < vault.n && it < 0; i++) if (vault.items[i].source && !strcmp(vault.items[i].source, page)) it = i;
  if (it < 0) { say("It's in your vault (not found here: another vault?)"); return; }
  query[0] = 0; cfg.lmode = 0; refilter();
  locate_item = it; screen = S_LIBRARY; sfx(SFX_OPEN); say("Here it is in your Library");
}
// ----- your own tags, picked on the save page (screens/web.c) -----
// The tags you've given before (newest first, DATA/own_tags.txt) as chips to pick, + New to type one;
// the picked ones go at the front of the item's tags (yours before the site's: they're what shows and
// is searched first), and to the front of this list.
static void otag_load(void) {
  otag_n = 0;
  FILE *f = fopen(DATA "/own_tags.txt", "r");
  char l[64];
  while (f && otag_n < 40 && fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (l[0]) snprintf(otag_list[otag_n++], 48, "%s", l); }
  if (f) fclose(f);
}
static void otag_save(void) {
  FILE *f = fopen(DATA "/own_tags.txt", "w");
  if (!f) return;
  for (int k = 0; k < otag_n; k++) fprintf(f, "%s\n", otag_list[k]);
  fclose(f);
}
static void otag_add(const char *t) { // (a new one: picked, at the front)
  char c[48]; size_t j = 0;
  for (const char *p = t; *p && j < sizeof c - 1; p++) c[j++] = *p == ' ' ? '_' : (char)tolower((unsigned char)*p);
  c[j] = 0;
  if (!c[0]) return;
  for (int k = 0; k < otag_n; k++) if (!strcmp(otag_list[k], c)) { otag_pick[k] = 1; return; }
  if (otag_n == 40) otag_n--;
  memmove(otag_list[1], otag_list[0], sizeof otag_list[0] * otag_n); memmove(otag_pick + 1, otag_pick, otag_n);
  snprintf(otag_list[0], 48, "%s", c); otag_pick[0] = 1; otag_n++;
}
