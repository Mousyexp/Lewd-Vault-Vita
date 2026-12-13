// Syncing with the desktop app over Wi-Fi (Settings → Wi-Fi transfer open, paired with the code): the
// requests wifi.c hands over (wf_sync_call), done here on the drawing thread, where the vault is.
//   GET  /sync/state   this vault's logs, counts, places in videos and favourites, for the PC to compare
//   POST /sync/apply   what the PC worked out for here: details changed, items deleted, counts, places,
//                      and its favourites (made one with ours, the list both last agreed on known)
//   GET  /sync/health  what's wrong in this vault: files missing, thumbnails missing, the same item twice
// Items are the same on both sides when added at the same time under the same name (the PC matches them;
// ids here are this vault's). Compiled inside main.c, after favs.c.

#define FAV_PC_BASE DATA "/fav_pc_base.tsv"

static char *wf_file_text(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  char *b = n >= 0 && n < 8 * 1024 * 1024 ? malloc((size_t)n + 1) : NULL;
  if (b) { size_t got = fread(b, 1, (size_t)n, f); b[got] = 0; }
  fclose(f);
  return b;
}
static int wf_file_put(const char *path, const char *s) {
  char tmp[300];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  size_t n = strlen(s);
  int ok = fwrite(s, 1, n, f) == n;
  if (fclose(f) != 0) ok = 0;
  if (!ok) { sceIoRemove(tmp); return -1; }
  sceIoRemove(path);
  return sceIoRename(tmp, path) < 0 ? -1 : 0;
}
static int item_by_id(const char *id) {
  for (int i = 0; i < vault.n; i++) if (!strcmp(vault.items[i].id, id)) return i;
  return -1;
}

static char *sync_state(void) {
  saver_flush(); // (favourites and the like written out first)
  WfBuf b = {0};
  char *ed = lv_log_text(&vault, 0), *del = lv_log_text(&vault, 1), *vw = lv_views_csv(&vault), *fv = wf_file_text(DATA "/favorites.tsv");
  wf_bstr(&b, "{\"edits\":"); wf_json(&b, ed ? ed : "");
  wf_bstr(&b, ",\"deleted\":"); wf_json(&b, del ? del : "");
  wf_bstr(&b, ",\"views\":"); wf_json(&b, vw ? vw : "");
  wf_bstr(&b, ",\"favs\":"); wf_json(&b, fv ? fv : "");
  free(ed); free(del); free(vw); free(fv);
  char num[160];
  wf_bstr(&b, ",\"resume\":[");
  for (int k = 0; k < nresume; k++) {
    if (k) wf_bstr(&b, ",");
    wf_bstr(&b, "["); wf_json(&b, resumes[k].id);
    snprintf(num, sizeof num, ",%d,%.0f]", resumes[k].t, resumes[k].at);
    wf_bstr(&b, num);
  }
  snprintf(num, sizeof num, "],\"untraceable\":%d,\"items\":%d}", vault.untraceable ? 1 : 0, vault.n);
  wf_bstr(&b, num);
  return b.s;
}

// a string value, whole (malloc'd)
static char *jdup(const Json *j, int tok) {
  if (tok < 0) return NULL;
  size_t cap = (size_t)(j->t[tok].end - j->t[tok].start) + 1;
  char *s = malloc(cap);
  if (s) json_str(j, tok, s, cap);
  return s;
}
static char *sync_apply(const char *in) {
  Json j;
  if (json_parse(&j, in, strlen(in)) != 0) return NULL;
  int edits = 0, gone = 0, counts = 0, places = 0, fav_add = 0, fav_rm = 0;
  char id[128], col[40], *val;
  // details changed on the PC (each noted in edits.csv here too, as made now)
  int a = json_get(&j, 0, "edits");
  for (int k = 0; a >= 0 && k < j.t[a].size; k++) {
    int r = json_at(&j, a, k);
    json_str(&j, json_at(&j, r, 0), id, sizeof id);
    json_str(&j, json_at(&j, r, 1), col, sizeof col);
    val = jdup(&j, json_at(&j, r, 2));
    int i = item_by_id(id);
    if (i >= 0 && val && lv_item_set(&vault, i, col, val) == 0) { edits++; edited(); }
    free(val);
  }
  // counts: each the larger
  a = json_get(&j, 0, "views");
  for (int k = 0; a >= 0 && k < j.t[a].size; k++) {
    int r = json_at(&j, a, k);
    char last[40], ll[40];
    json_str(&j, json_at(&j, r, 0), id, sizeof id);
    json_str(&j, json_at(&j, r, 2), last, sizeof last);
    json_str(&j, json_at(&j, r, 4), ll, sizeof ll);
    int i = item_by_id(id);
    if (i < 0) continue;
    lv_view_merge(&vault, &vault.items[i], (long long)json_num(&j, json_at(&j, r, 1)), last, (long long)json_num(&j, json_at(&j, r, 3)), ll, json_num(&j, json_at(&j, r, 5)));
    counts++;
  }
  // where videos were left: the later wins
  a = json_get(&j, 0, "resume");
  for (int k = 0; a >= 0 && k < j.t[a].size; k++) {
    int r = json_at(&j, a, k);
    json_str(&j, json_at(&j, r, 0), id, sizeof id);
    int t = (int)json_num(&j, json_at(&j, r, 1));
    double at = json_num(&j, json_at(&j, r, 2));
    if (!id[0] || strlen(id) >= sizeof resumes->id || item_by_id(id) < 0) continue;
    int q = resume_find(id);
    if (q >= 0 && resumes[q].at >= at) continue;
    if (q < 0) {
      if (nresume == capresume) {
        int c = capresume ? capresume * 2 : 32;
        Resume *nr = realloc(resumes, c * sizeof *nr);
        if (!nr) continue;
        resumes = nr; capresume = c;
      }
      q = nresume++;
      snprintf(resumes[q].id, sizeof resumes[q].id, "%s", id);
    }
    if (t <= 0) { resumes[q] = resumes[--nresume]; } else { resumes[q].t = t; resumes[q].at = at; }
    resume_dirty = 1; places++;
  }
  if (places) resume_save();
  // deleted on the PC: out here too (to _trash), noted in deleted.csv
  a = json_get(&j, 0, "delete");
  if (a >= 0 && j.t[a].size > 0) {
    saver_flush();
    pthread_mutex_lock(&vmx);
    for (int k = 0; k < j.t[a].size; k++) {
      json_str(&j, json_at(&j, a, k), id, sizeof id);
      int i = item_by_id(id);
      if (i >= 0 && lv_vault_delete(&vault, i, 0) == 0) gone++;
    }
    if (gone) lv_vault_save_index(&vault);
    pthread_mutex_unlock(&vmx);
    if (gone) library_shrank();
  }
  // favourites: the PC's list and ours made one, knowing the list we last agreed on
  char *merged = NULL;
  int fv = json_get(&j, 0, "favs");
  if (fv >= 0 && j.t[fv].type == J_STR) {
    char *theirs = jdup(&j, fv);
    saver_flush();
    if (theirs && wf_file_put(DATA "/fav_pc_theirs.tsv", theirs) == 0 &&
        lv_favs_merge(DATA "/favorites.tsv", DATA "/fav_pc_theirs.tsv", FAV_PC_BASE, DATA "/fav_pc_merged.tsv", &fav_add, &fav_rm) == 0) {
      merged = wf_file_text(DATA "/fav_pc_merged.tsv");
      if (merged && wf_file_put(DATA "/favorites.tsv", merged) == 0) { wf_file_put(FAV_PC_BASE, merged); favs_loaded = 0; }
    }
    sceIoRemove(DATA "/fav_pc_theirs.tsv");
    sceIoRemove(DATA "/fav_pc_merged.tsv");
    free(theirs);
  }
  json_free(&j);
  if (edits || counts) save_edits_now();
  if (counts) views_save_async();
  if (edits || gone || counts || places || fav_add || fav_rm) say("Synced with the desktop app");
  WfBuf b = {0};
  char num[200];
  snprintf(num, sizeof num, "{\"edits\":%d,\"deleted\":%d,\"counts\":%d,\"places\":%d,\"favsAdded\":%d,\"favsRemoved\":%d,\"favs\":", edits, gone, counts, places, fav_add, fav_rm);
  wf_bstr(&b, num);
  wf_json(&b, merged ? merged : "");
  wf_bstr(&b, "}");
  free(merged);
  return b.s;
}

// What's wrong: files the index lists but the card hasn't, items without a thumbnail, the same
// item twice (same name, same size on the card)
static int cmp_dupe(const void *x, const void *y) {
  const LvItem *a = &vault.items[*(const int *)x], *b = &vault.items[*(const int *)y];
  int c = strcmp(a->name, b->name);
  return c ? c : *(const int *)x - *(const int *)y;
}
static char *sync_health(void) {
  int missing = 0, nothumb = 0, dups = 0;
  WfBuf names = {0};
  int *idx = malloc((vault.n + 1) * sizeof *idx), m = 0;
  for (int i = 0; i < vault.n; i++) {
    const LvItem *it = &vault.items[i];
    if (!it->path) missing++;
    if (!it->thumb[0]) nothumb++;
    if (idx && it->path && it->name[0]) idx[m++] = i;
  }
  if (idx) {
    qsort(idx, m, sizeof *idx, cmp_dupe);
    int listed = 0;
    for (int k = 1; k < m; k++) {
      const LvItem *a = &vault.items[idx[k - 1]], *b = &vault.items[idx[k]];
      if (strcmp(a->name, b->name)) continue;
      SceIoStat sa, sb;
      if (sceIoGetstat(a->path, &sa) < 0 || sceIoGetstat(b->path, &sb) < 0 || sa.st_size != sb.st_size) continue;
      dups++;
      if (listed++ < 10) { if (names.n) wf_bstr(&names, ","); wf_json(&names, b->name); }
    }
    free(idx);
  }
  WfBuf b = {0};
  char num[200];
  snprintf(num, sizeof num, "{\"items\":%d,\"missing\":%d,\"noThumb\":%d,\"twice\":%d,\"twiceNames\":[", vault.n, missing, nothumb, dups);
  wf_bstr(&b, num);
  if (names.s) wf_bstr(&b, names.s);
  wf_bstr(&b, "]}");
  free(names.s);
  return b.s;
}

// (each frame, on the drawing thread: a request waiting, done)
static void wf_sync_tick(void) {
  pthread_mutex_lock(&wf_jmx);
  int job = wf_job, gen = wf_job_gen;
  char *in = wf_job_in;
  wf_job_in = NULL;
  pthread_mutex_unlock(&wf_jmx);
  if (!job) return;
  char *out = !loaded_vault ? NULL : job == 1 ? sync_state() : job == 2 ? (in ? sync_apply(in) : NULL) : sync_health();
  free(in);
  if (!out) out = strdup("{\"error\":\"It couldn't be done\"}");
  pthread_mutex_lock(&wf_jmx);
  if (wf_job_gen == gen && wf_job == job) { wf_job_out = out; wf_job = 0; out = NULL; }
  pthread_mutex_unlock(&wf_jmx);
  free(out);
}
