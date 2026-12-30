// When the app closed by itself: the Vita writes a report of that beside the vaults (ux0:data/psp2core-*.psp2dmp), and only a PC
// could make anything of it. The newest that's this app's is read as the app starts (core/dump.h), once, on a helper's thread, and
// what it comes to is one line, in Settings: which thread it was, why, where in the code. Whoever puts the app right needs no more
// than that. Compiled inside main.c.
static char closed_line[200], closed_when[24]; // (the helper's till closed_st is above 0)
static volatile int closed_st;                 // (1 there's one that was seen before, or none; 2 a new one)
#define CLOSED_FILE DATA "/closed.txt"         // (the report's name, its day, its line)
static void *closed_main(void *arg) {
  (void)arg;
  char seen[160] = "", last[160] = "";
  char *t = file_text(CLOSED_FILE);
  if (t) {
    char *a = strchr(t, '\n'), *b = a ? strchr(a + 1, '\n') : NULL;
    if (b) { *a = *b = 0; b[1 + strcspn(b + 1, "\r\n")] = 0; snprintf(seen, sizeof seen, "%s", t); snprintf(closed_when, sizeof closed_when, "%s", a + 1); snprintf(closed_line, sizeof closed_line, "%s", b + 1); }
    free(t);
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
    MemF f = {0};
    mf_printf(&f, "%s\n%s\n%s\n", best, closed_when, closed_line);
    file_save(CLOSED_FILE, &f);
    LOG("closed by itself, %s: %s\n", closed_when, closed_line);
    flag_set(closed_st, 2);
    return NULL;
  }
  flag_set(closed_st, 1);
  return NULL;
}
static void closed_start(void) { aside(closed_main, NULL, 96); }
static void closed_look(void) { // (said once, over the first page that's there to be used)
  static int told;
  if (told || flag_get(closed_st) != 2 || frame_no < 240 || message_until > frame_no) return;
  told = 1;
  say("The app closed by itself last time. Settings, App data has where: that helps to put it right");
  message_until = frame_no + 420;
}
