// When the app closed by itself: the Vita writes a report of that beside the vaults (ux0:data/psp2core-*.psp2dmp), and only a PC
// could make anything of it. The newest that's this app's is read as the app starts (core/dump.h), once, on a helper's thread, and
// what it comes to is one line: which thread it was, why, where in the code. With it goes what the app itself had written down till
// then, if it closed while Comics was being opened (core/trail.h). Whoever puts the app right needs no more than that: it's shown in a
// window over the first page (screens/closed_ui.c), and again from Settings. Compiled inside main.c.
static char closed_line[200], closed_when[24]; // (the helper's till closed_st is above 0)
static volatile int closed_read; // (what it had written down till then has been looked at)
static volatile int closed_st;                 // (1 there's one that was seen before, or none; 2 a new one)
static char closed_did[8][LV_TRAIL_LINE]; static int nclosed_did; // (where the page was, the memory, what each thread was at)
#define CLOSED_FILE DATA "/closed.txt"         // (the report's name, its day, its line; then those)
#define CLOSED_TRAIL DATA "/comics_trail.txt"
static void closed_keep(const char *name) {
  MemF f = {0};
  mf_printf(&f, "%s\n%s\n%s\n", name, closed_when, closed_line);
  for (int k = 0; k < nclosed_did; k++) mf_printf(&f, "%s\n", closed_did[k]);
  file_save(CLOSED_FILE, &f);
}
static void *closed_main(void *arg) {
  (void)arg;
  char seen[160] = "", last[160] = "";
  char *t = file_text(CLOSED_FILE);
  if (t) {
    char *a = strchr(t, '\n'), *b = a ? strchr(a + 1, '\n') : NULL;
    if (b) {
      char *l = b + 1 + strcspn(b + 1, "\r\n");
      const int more = *l != 0;
      *a = *b = *l = 0;
      snprintf(seen, sizeof seen, "%s", t); snprintf(closed_when, sizeof closed_when, "%s", a + 1); snprintf(closed_line, sizeof closed_line, "%s", b + 1);
      if (more) for (l++; *l && nclosed_did < COUNT(closed_did); ) { const size_t n = strcspn(l, "\r\n"); if (n) snprintf(closed_did[nclosed_did++], LV_TRAIL_LINE, "%.*s", (int)n, l); l += n; l += strspn(l, "\r\n"); }
    }
    free(t);
  }
  // (what it was at, if it was watched over then; taken in once)
  static char did[COUNT(closed_did)][LV_TRAIL_LINE];
  const int ndid = lv_trail_read(CLOSED_TRAIL, did, COUNT(did));
  sceIoRemove(CLOSED_TRAIL);
  flag_set(closed_read, 1);
  if (ndid) {
    memcpy(closed_did, did, sizeof did); nclosed_did = ndid;
    closed_line[0] = 0; snprintf(closed_when, sizeof closed_when, "Last time");
    for (int k = 0; k < ndid; k++) LOG("closed by itself, with: %s\n", did[k]);
  }
  SceKernelModuleInfo m; memset(&m, 0, sizeof m); m.size = sizeof m;
  const SceUID id = sceKernelGetModuleIdByAddr((void *)&closed_main);
  const int own = id > 0 && sceKernelGetModuleInfo(id, &m) >= 0 && m.module_name[0];
  // (their names have the second they were made in, first: the latest is the last of the alphabet)
  const SceUID d = own ? sceIoDopen("ux0:data") : -1;
  for (int round = 0; d >= 0 && round < 4; round++) { // (the latest may be another app's: so many are looked at)
    static SceIoDirent e;
    char best[160] = "";
    SceUID in_ = round ? sceIoDopen("ux0:data") : d;
    if (in_ < 0) break;
    for (memset(&e, 0, sizeof e); sceIoDread(in_, &e) > 0; memset(&e, 0, sizeof e))
      if (!strncmp(e.d_name, "psp2core-", 9) && strstr(e.d_name, ".psp2dmp") && !strstr(e.d_name, ".tmp") && strlen(e.d_name) < sizeof best && strcmp(e.d_name, best) > 0 && (!last[0] || strcmp(e.d_name, last) < 0)) strcpy(best, e.d_name);
    sceIoDclose(in_);
    if (!best[0] || strcmp(best, seen) <= 0) break; // (none that's newer than the one that was read)
    strcpy(last, best);
    char p[200], l[sizeof closed_line];
    snprintf(p, sizeof p, "ux0:data/%s", best);
    m.module_name[sizeof m.module_name - 1] = 0;
    if (!lv_dump_read(p, m.module_name, l, sizeof l)) continue;
    const time_t at = (time_t)strtoul(best + 9, NULL, 10);
    struct tm w; lv_local_tm(at, &w);
    snprintf(closed_line, sizeof closed_line, "%s", l);
    if (at > 1000000000) snprintf(closed_when, sizeof closed_when, "%d %s, %02d:%02d", w.tm_mday, (const char *const[]){"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"}[w.tm_mon % 12], w.tm_hour, w.tm_min); else snprintf(closed_when, sizeof closed_when, "Once");
    if (!ndid) nclosed_did = 0;
    closed_keep(best);
    LOG("closed by itself, %s: %s\n", closed_when, closed_line);
    flag_set(closed_st, 2);
    return NULL;
  }
  if (ndid) closed_keep(seen); // (without the Vita's report, or before that's all written)
  flag_set(closed_st, ndid ? 2 : 1);
  return NULL;
}
static void closed_start(void) { aside(closed_main, NULL, 96); }
