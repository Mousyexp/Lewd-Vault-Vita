// The app's own settings (DATA/config.txt).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the app's own settings (ux0:data/LWDV00001/config.txt) ----------
enum { LD_VIDEO, LD_PICTURE, LD_PREVIEW, LD_LIST, LD_COMIC, LD_DOWN, LD_UP, LD_PING, LD_N }; // (what's loaded; and the connection's checks)
static struct {
  char vault[512];
  int sort, kind, interval, shuffle, volume;
  int site, ratings, wsort; // the Browser's site, ratings (LV_R_* bits) and order
  char wquery[128], save_cat[192];
  int wpages, wsel; // where the Browser was: pages loaded, the post picked (it picks up there)
  int sounds;       // the interface sounds' volume, 0-100 (0: off)
  int dbltap, glow; // double tap in the full view: 0 zoom, 1 heart; the picture's colours behind it
  int wspan, wfull; // the Browser: Top's span (LV_SPAN_*), saves at full size
  int hide, tlock;  // SELECT shows: 0 the clock, 1 the calculator; touch lock's time (privacy.c)
  char local_vault[512]; // the last vault opened that isn't the Google Drive one (livearea.c)
  int lmode;             // the Library's mode: 0 everything, 1 pictures, 2 clips, 3 comics, 4 episodes (library_tools.c)
  int theme, bgstyle;    // the accent (0: the vault's own, else THEMES[theme - 1]) and the background (BGS)
  int sndpack;           // the interface sounds: SND_PACKS
  int conv;              // offline copies made the Vita's size by a conversion service: 0 off (as it starts), 1 on
  int acc_h, acc_s, acc_v; // the custom accent (theme 11): hue 0-359, saturation and value 0-100
  int onboarded;           // the three cards of the first start seen (an install from before them: yes)
  // reading comics (reader.c): pages or a strip, landscape or portrait, the page turn, the direction,
  // what taps do, what a double tap does, the rear touchpad
  int cmode, corient, canim, cdir, ctap, cdbl, cback;
  int cintro;            // the first comic's window (how to hold it, pages or a strip, which way) seen
  // the full views (viewopt.c): pictures' size and orientation, videos' size and orientation
  int ifit, iorient, vfit, vorient;
  int tscale;  // text size, in percent: 90, 100, 112 or 125 (0: 100)
  int accpic;  // the accent follows the picture shown
  int wsize;   // the Browser's card size: 1-3 (small, medium, large); 0 not set (medium)
  int rear_l, rear_r; // the rear touchpad's halves: REAR_* (0 not set: their defaults)
  int nodecor; // the little anime girls (decor.c) hidden
  int notags;  // a save doesn't ask for your own tags
  int datediv; // the Library's date labels (Newest/Oldest): off unless chosen
  int vloop;   // which videos go round and round isn't as usual: 1 the Library's and the Browser's clips don't, 2 the Browser's episodes do (the button under the bar)
  int vsys;    // MP4s through the system player (sceAvPlayer), not FFmpeg and the H.264 hardware
  int dsvc, dsort, dno, dmost, dlang, duncut, dheavy, donly, dwait; // Debrid (screens/debrid_ui.c): whose account (DB_TORBOX...; 0: not chosen yet), what's taken first, the qualities left out, the largest an episode may be in MB,
  //                  the language wanted first, uncensored ones, the codecs that are heavy going, 1: only what it has ready, how long one that isn't is waited for in seconds (0: as long as it gets further)
  int jav; // Episodes: JAV films too (screens/jav.c). Off till it's asked for
  int nosubs; // (an episode's subtitles, where it has them, aren't shown)
  int noshows; // the episode sites' own pictures and names, no show looked up (screens/shows.c)
  int oneprev; // in the Library only the chosen video moves, not all of those in sight (app/loops.c)
  int motion;  // a video's pictures: 0 evened out on the 60 Hz screen (lv_video_even); 1 as they are. It was `uneven` before
  int rdim, rwarm; // the comic reader's dimming (0-6: tenths) and warmth (0-5: fifths)
  int cspread; // the comic reader, landscape: two pages side by side (0 off, 1 on, 2 on with the cover alone)
  int streak_day, streak_n, streak_best; // days the app was opened in a row (day number, count, longest)
  int load_n[LD_N]; float load_ms[LD_N]; // how long things take to load over the Wi-Fi, on average, and what its checks said (speed.c)
  int eco;     // the battery saver: the clocks at the system's usual, no decorations, lighter (off unless chosen)
  int cel;     // the milestones already celebrated (a bit each; 1 << 30: those reached before there were any, marked)
  int owl;     // opened between midnight and five once (Night owl)
  int bsetup;  // the Browser's first-start window (default sources and order) done
  char bclip[48], bep[48], bcomic[48]; // the default Clips, Episodes and Comics sources, by name
  int dauto;   // Google Drive: the vault syncs by itself (synced.c)
  int noai;    // the Browser's Filter: what's AI-made is left out (off unless chosen)
} cfg = {"", 0, 0, 5, 0, 100, 1, 15, 2, "", "", 0, 0, 70, 0, 0, 0, 0, 0, 0, "", 0, 0, 0, 0, 0, 330, 65, 100, 0, 0, 0, 0, 0, 0, 0, 0};
static int glow_v2; // (the config had glowv: its glow is the new one's)
static int site_base; // (how many built-in sites there were when the site's number was written, sitev: your own come after them, and move along as that grows (custom_sites_load))
static void cfg_load(void) {
  cfg.sndpack = 3; // (Bubbly, from the start)
  FILE *f = app_open(DATA "/config.txt", "r");
  if (!f) { lv_write_mend(DATA "/config.txt"); f = app_open(DATA "/config.txt", "r"); } // (a write of it cut short)
  site_base = f ? 21 : LV_NBUILTIN; // (v1.0's, which said nothing of it)
  if (!f) return;
  int turn_tall = 0;
  int snd_chosen = 0; // (a sound pack picked since Bubbly became the default: kept; one from before: Bubbly)
  cfg.onboarded = 1; // (it was used before: unless it says otherwise, nothing to show)
  char line[600];
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    char *eq = strchr(line, '=');
    if (!eq) continue;
    *eq++ = 0;
    if (!strcmp(line, "vault")) snprintf(cfg.vault, sizeof cfg.vault, "%s", eq);
    else if (!strcmp(line, "sort")) cfg.sort = atoi(eq);
    else if (!strcmp(line, "kind")) cfg.kind = atoi(eq);
    else if (!strcmp(line, "interval")) cfg.interval = atoi(eq);
    else if (!strcmp(line, "shuffle")) cfg.shuffle = atoi(eq);
    else if (!strcmp(line, "volume")) cfg.volume = atoi(eq);
    else if (!strcmp(line, "site")) cfg.site = atoi(eq);
    else if (!strcmp(line, "ratings")) cfg.ratings = atoi(eq);
    else if (!strcmp(line, "wsort")) cfg.wsort = atoi(eq);
    else if (!strcmp(line, "wquery")) snprintf(cfg.wquery, sizeof cfg.wquery, "%s", eq);
    else if (!strcmp(line, "save_cat")) snprintf(cfg.save_cat, sizeof cfg.save_cat, "%s", eq);
    else if (!strcmp(line, "wpages")) cfg.wpages = atoi(eq);
    else if (!strcmp(line, "wsel")) cfg.wsel = atoi(eq);
    else if (!strcmp(line, "sounds")) cfg.sounds = atoi(eq);
    else if (!strcmp(line, "dbltap")) cfg.dbltap = atoi(eq) != 0;
    else if (!strcmp(line, "glow")) { cfg.glow = atoi(eq); if (cfg.glow < 0 || cfg.glow > 3) cfg.glow = 0; }
    else if (!strcmp(line, "sitev")) { site_base = atoi(eq); if (site_base < 21) site_base = 33; } // (2: those of December 2026)
    else if (!strcmp(line, "glowv")) glow_v2 = 1; // (saved since the backgrounds' four choices: kept as it is)
    else if (!strcmp(line, "wspan")) cfg.wspan = atoi(eq);
    else if (!strcmp(line, "wfull")) cfg.wfull = atoi(eq) != 0;
    else if (!strcmp(line, "hide")) cfg.hide = atoi(eq) != 0;
    else if (!strcmp(line, "tlock")) cfg.tlock = atoi(eq) & 3;
    else if (!strcmp(line, "local_vault")) snprintf(cfg.local_vault, sizeof cfg.local_vault, "%s", eq);
    else if (!strcmp(line, "lmode")) cfg.lmode = atoi(eq);
    else if (!strcmp(line, "theme")) cfg.theme = atoi(eq);
    else if (!strcmp(line, "bgstyle")) cfg.bgstyle = atoi(eq);
    else if (!strcmp(line, "sndpack")) cfg.sndpack = atoi(eq);
    else if (!strcmp(line, "sndv")) snd_chosen = atoi(eq) >= 2;
    else if (!strcmp(line, "conv")) cfg.conv = atoi(eq) != 0;
    else if (!strcmp(line, "acc_h")) cfg.acc_h = atoi(eq);
    else if (!strcmp(line, "acc_s")) cfg.acc_s = atoi(eq);
    else if (!strcmp(line, "acc_v")) cfg.acc_v = atoi(eq);
    else if (!strcmp(line, "onboarded")) cfg.onboarded = atoi(eq) != 0;
    else if (!strcmp(line, "tscale")) cfg.tscale = atoi(eq);
    else if (!strcmp(line, "accpic")) cfg.accpic = 0; // (the setting is gone: the accent stays the theme's)
    else if (!strcmp(line, "wsize")) cfg.wsize = atoi(eq);
    else if (!strcmp(line, "rear")) sscanf(eq, "%d,%d", &cfg.rear_l, &cfg.rear_r);
    else if (!strcmp(line, "autorot")) turn_tall = atoi(eq) != 0; // (a setting of its own once: the orientation's Auto now)
    else if (!strcmp(line, "nodecor")) cfg.nodecor = atoi(eq) != 0;
    else if (!strcmp(line, "notags")) cfg.notags = atoi(eq) != 0;
    else if (!strcmp(line, "datediv")) cfg.datediv = atoi(eq) != 0;
    else if (!strcmp(line, "vplayer")) cfg.vsys = atoi(eq) != 0;
    else if (!strcmp(line, "vloop")) cfg.vloop = atoi(eq) & 3;
    else if (!strcmp(line, "uneven")) cfg.motion = atoi(eq) == 1; // (from before: only "off" was somebody's choice)
    else if (!strcmp(line, "motion")) cfg.motion = atoi(eq) == 1; // (2 was pictures made up between them: gone)
    else if (!strcmp(line, "dauto")) cfg.dauto = atoi(eq) != 0;
    else if (!strcmp(line, "noshows")) cfg.noshows = atoi(eq) != 0;
    else if (!strcmp(line, "nosubs")) cfg.nosubs = atoi(eq) != 0;
    else if (!strcmp(line, "jav")) cfg.jav = atoi(eq) != 0;
    else if (!strcmp(line, "debrid")) sscanf(eq, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &cfg.dsvc, &cfg.dsort, &cfg.dno, &cfg.dmost, &cfg.dlang, &cfg.duncut, &cfg.dheavy, &cfg.donly, &cfg.dwait);
    else if (!strcmp(line, "oneprev")) cfg.oneprev = atoi(eq) != 0;
    else if (!strcmp(line, "cspread")) { cfg.cspread = atoi(eq); if (cfg.cspread < 0 || cfg.cspread > 2) cfg.cspread = 0; }
    else if (!strcmp(line, "reader_light")) { sscanf(eq, "%d,%d", &cfg.rdim, &cfg.rwarm); if (cfg.rdim < 0 || cfg.rdim > 6) cfg.rdim = 0; if (cfg.rwarm < 0 || cfg.rwarm > 5) cfg.rwarm = 0; }
    else if (!strcmp(line, "streak")) sscanf(eq, "%d,%d,%d", &cfg.streak_day, &cfg.streak_n, &cfg.streak_best);
    else if (!strcmp(line, "view")) sscanf(eq, "%d,%d,%d,%d", &cfg.ifit, &cfg.iorient, &cfg.vfit, &cfg.vorient);
    else if (!strcmp(line, "cintro")) cfg.cintro = atoi(eq) != 0;
    else if (!strcmp(line, "eco")) cfg.eco = atoi(eq) != 0;
    else if (!strcmp(line, "loads")) { for (int k = 0, n, v, used; k < LD_N && sscanf(eq, "%d:%d%n", &n, &v, &used) == 2; k++, eq += used + (eq[used] == ',')) if (n > 0 && v > 0) { cfg.load_n[k] = n; cfg.load_ms[k] = v / 100.0f; } }
    else if (!strcmp(line, "cel")) cfg.cel = atoi(eq);
    else if (!strcmp(line, "owl")) cfg.owl = atoi(eq) != 0;
    else if (!strcmp(line, "bsetup")) cfg.bsetup = atoi(eq) != 0;
    else if (!strcmp(line, "noai")) { cfg.noai = atoi(eq) != 0; lv_hide_ai(cfg.noai); }
    else if (!strcmp(line, "bclip")) snprintf(cfg.bclip, sizeof cfg.bclip, "%s", eq);
    else if (!strcmp(line, "bep")) snprintf(cfg.bep, sizeof cfg.bep, "%s", eq);
    else if (!strcmp(line, "bcomic")) snprintf(cfg.bcomic, sizeof cfg.bcomic, "%s", eq);
    else if (!strcmp(line, "comic")) sscanf(eq, "%d,%d,%d,%d,%d,%d,%d", &cfg.cmode, &cfg.corient, &cfg.canim, &cfg.cdir, &cfg.ctap, &cfg.cdbl, &cfg.cback);
  }
  fclose(f);
  if (!glow_v2) cfg.glow = 0; // (from before the four backgrounds: black now, the default)
  if (cfg.interval < 2 || cfg.interval > 60) cfg.interval = 5;
  if (cfg.volume < 0 || cfg.volume > 150) cfg.volume = 100;
  if (cfg.site < 0 || cfg.site >= LV_MAX_SITES) cfg.site = 0;
  if (!(cfg.ratings & 15)) cfg.ratings = 15;
  if (cfg.wsort < 0 || cfg.wsort > 3) cfg.wsort = 0;
  if (cfg.wpages < 0 || cfg.wpages > 50) cfg.wpages = 0;
  if (cfg.kind < 0 || cfg.kind > 3) cfg.kind = 0;
  if (cfg.lmode < 0 || cfg.lmode > 4) cfg.lmode = 0;
  if (cfg.theme < 0 || cfg.theme > NTHEMES + 1) cfg.theme = 0;
  cfg.acc_h = ((cfg.acc_h % 360) + 360) % 360;
  { int *c[] = {&cfg.cmode, &cfg.corient, &cfg.canim, &cfg.cdir, &cfg.ctap, &cfg.cdbl, &cfg.cback}; static const int top[] = {1, 1, 3, 1, 2, 2, 1};
    for (int k = 0; k < 7; k++) if (*c[k] < 0 || *c[k] > top[k]) *c[k] = 0; }
  { int *c[] = {&cfg.ifit, &cfg.iorient, &cfg.vfit, &cfg.vorient}; static const int top[] = {3, 2, 4, 2};
    for (int k = 0; k < 4; k++) if (*c[k] < 0 || *c[k] > top[k]) *c[k] = 0; }
  if (turn_tall && !cfg.iorient) cfg.iorient = cfg.vorient = 1;
  if (cfg.acc_s < 0 || cfg.acc_s > 100) cfg.acc_s = 65;
  if (cfg.tscale != 90 && cfg.tscale != 112 && cfg.tscale != 125) cfg.tscale = 100;
  if (cfg.acc_v < 25 || cfg.acc_v > 100) cfg.acc_v = 100;
  if (cfg.bgstyle < 0 || cfg.bgstyle > 3) cfg.bgstyle = 0;
  if (!snd_chosen || cfg.sndpack < 0 || cfg.sndpack > 3) cfg.sndpack = 3;
  if (cfg.sort < 0 || cfg.sort >= 10) cfg.sort = 0;
  if (cfg.wsel < 0) cfg.wsel = 0;
  if (cfg.sounds < 0 || cfg.sounds > 100) cfg.sounds = 70;
  if (cfg.wspan < 0 || cfg.wspan >= LV_NSPANS) cfg.wspan = 0;
}
static unsigned cfg_dirty_at; // (a change waiting to be written: when the last one was)
static int load_of(int kind, float *ms); // (speed.c)
static void cfg_write(void);
// (every change marks it; it's written a second after the last one, not on every press of a held
//  button, and at once before the app is put away: flush_settings)
static void cfg_save(void) { cfg_dirty_at = frame_no ? frame_no : 1; }
static void wq_config_values(char *q, size_t cap, int *site, int *sort, int *span); // (web.c)
static void cfg_write(void) {
  cfg_dirty_at = 0;
  MemF f = {0};
  char wq_[sizeof cfg.wquery]; int wsite_, wsort_, wspan_;
  wq_config_values(wq_, sizeof wq_, &wsite_, &wsort_, &wspan_);
  mf_printf(&f, "vault=%s\nsort=%d\nkind=%d\ninterval=%d\nshuffle=%d\nvolume=%d\nsite=%d\nratings=%d\nwsort=%d\nwquery=%s\nsave_cat=%s\nwpages=%d\nwsel=%d\nsounds=%d\ndbltap=%d\nglow=%d\nwspan=%d\nwfull=%d\nhide=%d\ntlock=%d\nlocal_vault=%s\nlmode=%d\ntheme=%d\nbgstyle=%d\nsndpack=%d\nconv=%d\nacc_h=%d\nacc_s=%d\nacc_v=%d\nonboarded=%d\ncomic=%d,%d,%d,%d,%d,%d,%d\nview=%d,%d,%d,%d\ntscale=%d\naccpic=%d\nsndv=2\nwsize=%d\nrear=%d,%d\nnodecor=%d\nnotags=%d\nglowv=2\nsitev=%d\n",
          cfg.vault, cfg.sort, cfg.kind, cfg.interval, cfg.shuffle, cfg.volume, wsite_, cfg.ratings, wsort_, wq_, cfg.save_cat,
          cfg.wpages, cfg.wsel, cfg.sounds, cfg.dbltap, cfg.glow, wspan_, cfg.wfull, cfg.hide, cfg.tlock, cfg.local_vault, cfg.lmode, cfg.theme, cfg.bgstyle, cfg.sndpack, cfg.conv, cfg.acc_h, cfg.acc_s, cfg.acc_v, cfg.onboarded,
          cfg.cmode, cfg.corient, cfg.canim, cfg.cdir, cfg.ctap, cfg.cdbl, cfg.cback, cfg.ifit, cfg.iorient, cfg.vfit, cfg.vorient, cfg.tscale, cfg.accpic, cfg.wsize, cfg.rear_l, cfg.rear_r, cfg.nodecor, cfg.notags, site_base);
  mf_printf(&f, "debrid=%d,%d,%d,%d,%d,%d,%d,%d,%d\n", cfg.dsvc, cfg.dsort, cfg.dno, cfg.dmost, cfg.dlang, cfg.duncut, cfg.dheavy, cfg.donly, cfg.dwait);
  mf_printf(&f, "vplayer=%d\nvloop=%d\nnoshows=%d\noneprev=%d\nmotion=%d\ndauto=%d\ncintro=%d\neco=%d\ncel=%d\nowl=%d\njav=%d\nnosubs=%d\n", cfg.vsys, cfg.vloop, cfg.noshows, cfg.oneprev, cfg.motion, cfg.dauto, cfg.cintro, cfg.eco, cfg.cel, cfg.owl, cfg.jav, cfg.nosubs);

  mf_printf(&f, "cspread=%d\nloads=", cfg.cspread);
  for (int k = 0; k < LD_N; k++) { float ms; const int n = load_of(k, &ms); mf_printf(&f, "%d:%d%s", n, (int)(ms * 100 + 0.5f), k < LD_N - 1 ? "," : "\n"); }
  mf_printf(&f, "bsetup=%d\nbclip=%s\nbep=%s\nbcomic=%s\nnoai=%d\n", cfg.bsetup, cfg.bclip, cfg.bep, cfg.bcomic, cfg.noai);
  mf_printf(&f, "datediv=%d\nreader_light=%d,%d\nstreak=%d,%d,%d\n", cfg.datediv, cfg.rdim, cfg.rwarm, cfg.streak_day, cfg.streak_n, cfg.streak_best);
  file_save(DATA "/config.txt", &f);
}
