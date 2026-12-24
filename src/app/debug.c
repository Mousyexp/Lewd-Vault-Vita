// Debug builds: the freeze detector and what each part still holds.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the freeze detector (Test build only) ----------
// (release builds run no watcher thread: nothing runs in the background that the app doesn't need.)
#ifdef LV_DEBUG
// A thread of its own watching the drawing thread's beat (frame_no): when it hasn't moved for half a
// second, it notes where it stopped (the last PT mark passed) and on which screen; when it moves again,
// how long it was. The last 30 go in ux0:data/LWDV00001/freezes.txt (the Test kit's reports list this
// session's): a freeze left anywhere names its place. Process time stops while the Vita sleeps, so a
// sleep is never taken for one.
typedef struct { const char *where; int screen; unsigned ms; time_t at; } Freeze;
static Freeze fz_log[16];
static int fz_n;
static pthread_mutex_t fz_mx = PTHREAD_MUTEX_INITIALIZER;
static char fz_text[4096]; // (the file: older lines first)
static void fz_note(const char *where, int scr, unsigned ms) {
  pthread_mutex_lock(&fz_mx);
  time_t now = time(NULL);
  if (fz_n < 16) fz_log[fz_n++] = (Freeze){where, scr, ms, now};
  struct tm l; lv_local_tm(now, &l);
  char line[128];
  snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d  %.1f s  after '%s'  screen %d\n",
           l.tm_year + 1900, l.tm_mon + 1, l.tm_mday, l.tm_hour, l.tm_min, ms / 1000.0, where ? where : "?", scr);
  // (the newest at the end, the oldest let go past 30 lines)
  size_t n = strlen(fz_text), ln = strlen(line);
  int lines = 0;
  for (size_t k = 0; k < n; k++) lines += fz_text[k] == '\n';
  while ((lines >= 30 || n + ln >= sizeof fz_text) && n) {
    char *e = strchr(fz_text, '\n');
    size_t cut = e ? (size_t)(e - fz_text) + 1 : n;
    memmove(fz_text, fz_text + cut, n - cut + 1);
    n -= cut; lines--;
  }
  memcpy(fz_text + n, line, ln + 1);
  MemF f = {0};
  mf_printf(&f, "%s", fz_text);
  pthread_mutex_unlock(&fz_mx);
  file_save(DATA "/freezes.txt", &f);
}
static void *fz_main(void *a) {
  (void)a;
  pin_to_core(1);
  { // (the last session's, kept)
    FILE *f = fopen(DATA "/freezes.txt", "r");
    if (f) { size_t n = fread(fz_text, 1, sizeof fz_text - 1, f); fz_text[n] = 0; fclose(f); }
  }
  unsigned last = *(volatile unsigned *)&frame_no;
  uint64_t since = sceKernelGetProcessTimeWide();
  int stuck = 0, scr = 0;
  const char *where = NULL;
  for (;;) {
    sceKernelDelayThread(100 * 1000);
    unsigned f = *(volatile unsigned *)&frame_no;
    uint64_t now = sceKernelGetProcessTimeWide();
    if (f != last) {
      if (stuck) fz_note(where, scr, (unsigned)((now - since) / 1000));
      last = f; since = now; stuck = 0;
      continue;
    }
    if (!stuck && now - since > 500000) { stuck = 1; where = (const char *)pt_where; scr = *(volatile int *)&screen; }
  }
  return NULL;
}
static void fz_start(void) {
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 32 * 1024);
  if (pthread_create(&t, &at, fz_main, NULL) == 0) pthread_detach(t);
}
#else
static void fz_start(void) { }
#endif
#ifdef LV_DEBUG
// (debug builds, at each change of screen: what each part still holds, to find what a screen leaves behind)
static const char *res_extra(void) {
  static char out[256];
  int sb = 0, st = 0, mt = 0, bg = 0;
  for (int k = 0; k < 6; k++) sb += scr_buf[k] != NULL;
  for (int k = 0; k < 96 + LV_MAX_SITES; k++) st += (site_logo[k].t[0] != NULL) + (site_logo[k].t[1] != NULL);
  for (int k = 0; k < 3; k++) bg += vb_big[k].t != NULL;
  for (int k = 0; k < MG_KEPT; k++) mt += mg.ptex[k] != NULL;
  snprintf(out, sizeof out, "sheets=%d+%d+%d+%d+%d scrbuf=%d big=%d fade=%d wv=%d ink=%d,%d%% sites=%d pages=%d banner=%d wheel=%d posts=%d books=%d",
           tray_sheets(&lib_tray), tray_sheets(&web_tray), tray_sheets(&vb_tray), tray_sheets(&mg_tray), tray_sheets(&fav_tray),
           sb, big_tex != NULL, fade_tex != NULL, wv_tex != NULL, ink_n, ink_page[ink_now].foot * 100 / INK_PX, st, mt, bg, wheel_tex != NULL, nposts, mg.nbooks);
  return out;
}
#endif
