// Undo: a delete held back a few seconds.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- Undo: a delete held back a few seconds ----------
// (vault_drop_undo: the items leave the list at once, as ever, but nothing is written yet. For five
//  seconds a glass pill says so, with an Undo: a tap on it, or △, puts them back where they were. Gone by
//  itself, or another delete, an item saved into the vault, the vault closed: the index and the files go
//  then, and only then are the PC and Drive told of it (the sync's log: an item taken back was deleted by the
//  next sync). The items' strings stay in the vault's arena meanwhile, so a copy of each item is all it keeps.
//  If the app stops in between nothing was deleted: the safe way round)
#define UNDO_FR 300
static struct { LvItem *it; LvHot *hot; int *at; int n, after; char *tr, *noted; unsigned at0; } undo;
static Spring undo_sp; static float undo_t; // (the pill: 0 away, 1 up; on a spring)
static char undo_msg[64];
static void icon(const char *name, float cx, float cy, unsigned col);
static void library_shrank(void);
static void undo_forget(void) {
  free(undo.it); free(undo.hot); free(undo.at);
  undo.it = NULL; undo.hot = NULL; undo.at = NULL; undo.n = 0; undo.tr = undo.noted = NULL;
}
// (the delete made for good: the index without them, then the files to _trash)
static void undo_commit(void) {
  if (!undo.tr) return;
  char *tr = undo.tr;
  lv_vault_removed(undo.noted);
  undo_forget();
  vault.index_dirty = 1; // (written without them already, maybe, with something else: again, with the log's word of it)
  if (index_save_async() != 0) say("The index couldn't be written");
  trash_async(tr);
}
// (the items back in their places, in order: each one's old place is right once those before it are in)
static void undo_restore(void) {
  if (!undo.tr) return;
  pthread_mutex_lock(&vmx);
  for (int k = 0; k < undo.n; k++) {
    int i = undo.at[k];
    if (i > vault.n) i = vault.n;
    memmove(&vault.items[i + 1], &vault.items[i], (size_t)(vault.n - i) * sizeof *vault.items);
    memmove(&vault.hot[i + 1], &vault.hot[i], (size_t)(vault.n - i) * sizeof *vault.hot);
    vault.items[i] = undo.it[k];
    vault.hot[i] = undo.hot[k];
    if (vault.hot[i].cat >= 0 && vault.hot[i].cat < vault.ncats) vault.cat_counts[vault.hot[i].cat]++;
    vault.n++;
  }
  vault.index_dirty = 1;
  lv_vault_moved(&vault);
  pthread_mutex_unlock(&vmx);
  free(undo.tr); free(undo.noted);
  undo_forget();
  index_save_async(); // (written already if something else saved it meanwhile: again, with them)
  library_shrank();
}
// vault_drop, with an Undo for a few seconds (the Library's deletes and Clean up's)
static int vault_drop_undo(const unsigned char *drop, int *ok) {
  undo_commit(); // (an earlier one: for good now)
  pthread_mutex_lock(&vmx);
  int cnt = 0;
  for (int i = 0; i < vault.n; i++) cnt += drop[i] != 0;
  LvItem *its = cnt ? malloc(cnt * sizeof *its) : NULL;
  LvHot *hot = cnt ? malloc(cnt * sizeof *hot) : NULL;
  int *at = cnt ? malloc(cnt * sizeof *at) : NULL;
  if (!its || !hot || !at) { pthread_mutex_unlock(&vmx); free(its); free(hot); free(at); return vault_drop(drop, ok); }
  for (int i = 0, k = 0; i < vault.n; i++) if (drop[i]) { its[k] = vault.items[i]; hot[k] = vault.hot[i]; at[k++] = i; }
  char *tr = NULL, *noted = NULL;
  int n = lv_vault_remove(&vault, drop, &tr, &noted);
  pthread_mutex_unlock(&vmx);
  if (ok) *ok = 1;
  if (!n) { free(its); free(hot); free(at); free(tr); free(noted); return 0; }
  if (!tr) tr = strdup(lv_delete_for_good ? "1\n" : "0\n");
  if (!tr) { free(its); free(hot); free(at); lv_vault_removed(noted); index_save_async(); return n; }
  undo.it = its; undo.hot = hot; undo.at = at; undo.n = n; undo.after = vault.n; undo.tr = tr; undo.noted = noted;
  undo.at0 = frame_no ? frame_no : 1;
  if (n == 1) snprintf(undo_msg, sizeof undo_msg, "%s", lv_delete_for_good ? "Deleted" : "Moved to the trash");
  else snprintf(undo_msg, sizeof undo_msg, lv_delete_for_good ? "%d deleted" : "%d moved to the trash", n);
  message_until = 0; // (the pill says it: no other message over it)
  return n;
}
// (where the pill is: over the bar, where the messages come)
static void undo_rect(float *x, float *y, float *w, float *h) {
  *w = text_w(16, undo_msg) + 44 + 28 + 106; *h = 44;
  *x = W / 2 - *w / 2; *y = H - BAR - 62;
}
static void undo_watch(void) {
  if (undo.tr && (vault.n != undo.after || !loaded_vault || frame_no - undo.at0 >= UNDO_FR || screen == S_COVER || screen == S_CALC)) undo_commit();
  if (undo.tr && frame_no - undo.at0 > 6) {
    float x, y, w, h;
    undo_rect(&x, &y, &w, &h);
    if (hit((int)x, (int)y, (int)w, (int)h) || (in.pressed & SCE_CTRL_TRIANGLE)) {
      in.tap = 0; in.pressed &= ~SCE_CTRL_TRIANGLE;
      int n = undo.n;
      undo_restore();
      sfx(SFX_DONE);
      say(n == 1 ? "It's back" : "They're back");
    }
  }
  undo_t = spring(&undo_sp, undo.tr ? 1 : 0, 0.26f, undo.tr ? 0.74f : 1, 0.004f);
}
static void undo_draw(void) {
  if (undo_t <= 0.01f || screen == S_COVER || screen == S_CALC) return;
  float x, y, w, h;
  undo_rect(&x, &y, &w, &h);
  const int a = 240;
  GROUP(0, (1 - undo_t) * 34, 0.9f + 0.1f * undo_t, x + w / 2, y + h / 2, undo_t * 1.4f); // (up from the bar, a little past its place and back)
  // (a glass pill, as the messages are; its right end a brighter glass button with the Undo)
  rrect_round(x, y + 4, w, h, h / 2, RGBA(0, 0, 0, a / 3));
  rrect_round(x, y, w, h, h / 2, with_alpha(mix_col(SURF2, RGBA(0, 0, 0, 255), 0.35f), a * 235 / 255));
  rrect_round(x + 1, y, w - 2, h, h / 2, with_alpha(TEXT, a / 9));
  rrect_round(x + 2, y + 1, w - 4, h - 2, h / 2 - 1, with_alpha(mix_col(SURF2, ACC, 0.2f), a * 235 / 255));
  sheen(x + 2, y + 1, w - 4, h - 2, h / 2 - 1, 0, 0.6f, a / 8);
  icon("trash", x + 28, y + h / 2, with_alpha(ACC, a));
  text(x + 46, y + h / 2 + 6, with_alpha(TEXT, a), 16, undo_msg);
  float bw = 98, bx = x + w - bw - 5, by = y + 5, bh = h - 10;
  rrect_round(bx, by, bw, bh, bh / 2, with_alpha(ACC, a * 70 / 255));
  sheen(bx, by, bw, bh, bh / 2, 0, 0.6f, a / 6);
  icon("undo", bx + 20, by + bh / 2, with_alpha(TEXT, a));
  text(bx + 36, by + bh / 2 + 6, with_alpha(TEXT, a), 16, "Undo");
  // (the time it has left: a thin line under the button, running down)
  float left = undo.tr ? 1 - run(undo.at0, UNDO_FR) : 0;
  SOFT(1);
  if (left > 0) rrect_round(bx + 12, by + bh - 4, (bw - 24) * left, 2, 1, with_alpha(TEXT, a * 150 / 255));
}
