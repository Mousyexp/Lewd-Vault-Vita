// (defined further on, used here)
static void vc_tri(float cx, float cy, float s, unsigned c);
static void round_tri(float cx, float cy, float s, unsigned c);
static int text_wrap(int x, int y, unsigned c, int size, const char *s, int w, int lh);
// The slideshow as the PC runs it, and Continue watching. Compiled inside main.c.
//
// A session climbs the NSFW levels: the first stage holds the levels from the start up to "first
// stage up to", then one level at a time to the last, each for some minutes; slides go from slow to
// faster and faster (the pace eases in, as the PC's "accel" curve). While it runs, what's above the
// level reached is locked in the Library. Only time with the app open counts; a session left alone for
// six hours ends (the PC's SESSION_IDLE_HOURS). Its plan and its clock are in ux0:data/LWDV00001/
// slideshow.txt. "Simple" is the old slideshow: the same few seconds each, everything in the Library.
//
// Continue watching: where a video was left, in the vault's _app/kv/resume.json, as the PC keeps it
// ({"<id>": {"t": seconds, "at": ms since 1970}}; encrypted in an Untraceable vault), so a video
// stopped on the PC carries on on the Vita and the other way round.

// ---------- Continue watching ----------
typedef struct { char id[48]; int t; double at; } Resume;
static Resume *resumes;
static int nresume, capresume, resume_dirty;

static void resume_path(char *o, size_t n) { snprintf(o, n, "%s/_app/kv/resume.json", vault.root); }
static void resume_load(void) {
  free(resumes);
  resumes = NULL;
  nresume = capresume = resume_dirty = 0;
  char p[700];
  resume_path(p, sizeof p);
  size_t n = 0;
  uint8_t *b = lv_read_all(p, lv_key(&vault), &n);
  if (!b) return;
  Json j;
  if (json_parse(&j, (const char *)b, n) == 0) {
    if (j.n && j.t[0].type == J_OBJ && j.t[0].size > 0) {
      capresume = j.t[0].size;
      resumes = calloc(capresume, sizeof *resumes);
      for (int v = json_at(&j, 0, 0); resumes && v > 0; v = json_next(&j, 0, v)) {
        if (j.t[v].type != J_OBJ) continue;
        Resume *r = &resumes[nresume];
        json_str(&j, v - 1, r->id, sizeof r->id);
        r->t = (int)json_gn(&j, v, "t");
        r->at = json_gn(&j, v, "at");
        if (r->id[0] && r->t > 0) nresume++;
      }
      if (!resumes) capresume = 0;
    }
    json_free(&j);
  }
  free(b);
}
static int resume_find(const char *id) {
  for (int k = 0; k < nresume; k++) if (!strcmp(resumes[k].id, id)) return k;
  return -1;
}
static double resume_at(const LvItem *it) { const int k = resume_find(it->id); return k < 0 ? 0 : resumes[k].at; } // (when)
static int resume_of(const LvItem *it) { int k = vault.hot[it - vault.items].left ? resume_find(it->id) : -1; return k < 0 ? 0 : resumes[k].t; }
// (whose they are, marked in the items' hot records: a filter or the row over the grid asks of thousands)
static void resume_marks(void) {
  LvIds ids = {0};
  for (int i = 0; i < vault.n; i++) vault.hot[i].left = 0;
  for (int k = 0; k < nresume; k++) { const int i = lv_ids_find(&ids, &vault, resumes[k].id); if (i >= 0) vault.hot[i].left = 1; }
  lv_ids_free(&ids);
}
// secs: where it stopped, and when that was (0: it was watched to the end, or hardly begun: forgotten). 1: that's new
static int resume_put(const char *id, int secs, double at) {
  if (!id[0] || strlen(id) >= sizeof resumes->id) return 0;
  int k = resume_find(id);
  if (secs <= 0) {
    if (k < 0) return 0;
    resumes[k] = resumes[--nresume];
    return resume_dirty = 1;
  }
  if (k < 0) {
    if (nresume == capresume) {
      int c = capresume ? capresume * 2 : 32;
      Resume *nr = realloc(resumes, c * sizeof *nr);
      if (!nr) return 0;
      resumes = nr;
      capresume = c;
    }
    k = nresume++;
    snprintf(resumes[k].id, sizeof resumes[k].id, "%s", id);
    resumes[k].t = 0;
  }
  if (resumes[k].t == secs) return 0;
  resumes[k].t = secs;
  resumes[k].at = at;
  return resume_dirty = 1;
}
static int rows_due; // (what was left part way isn't what it was: the row over the Library's grid made again as it's gone back to: library.c)
static void resume_set(const LvItem *it, int secs) {
  if (resume_put(it->id, secs, (double)time(NULL) * 1000.0)) rows_due = 1;
  vault.hot[it - vault.items].left = resume_find(it->id) >= 0;
}
static void resume_save(void) {
  if (!resume_dirty || !vault.root[0]) return;
  size_t cap = 16 + (size_t)nresume * 160; // (an id of up to 97 characters, escaped, and its numbers)
  char *s = malloc(cap);
  if (!s) return;
  size_t o = 0;
  s[o++] = '{';
  for (int k = 0; k < nresume; k++) {
    char id[100];
    size_t m = 0;
    for (const char *c = resumes[k].id; *c && m < sizeof id - 3; c++) {
      if (*c == '"' || *c == '\\') id[m++] = '\\';
      if ((unsigned char)*c >= 32) id[m++] = *c;
    }
    id[m] = 0;
    o += snprintf(s + o, cap - o, "%s\"%s\":{\"t\":%d,\"at\":%.0f}", k ? "," : "", id, resumes[k].t, resumes[k].at);
    if (o >= cap - 2) { free(s); return; }
  }
  s[o++] = '}';
  s[o] = 0;
  static char made_for[512]; // (its folders made once a vault, not each time)
  if (strcmp(made_for, vault.root)) {
    char p[700];
    snprintf(p, sizeof p, "%s/_app", vault.root);
    sceIoMkdir(p, 0777);
    snprintf(p, sizeof p, "%s/_app/kv", vault.root);
    sceIoMkdir(p, 0777);
    snprintf(made_for, sizeof made_for, "%s", vault.root);
  }
  // (written by the saving thread: closing the full view doesn't wait for the card)
  vault_job("_app/kv/resume.json", &(SaveJob){.data = s});
  resume_dirty = 0;
}

// ---------- the session ----------
enum { PRE_SIMPLE, PRE_GENTLE, PRE_STANDARD, PRE_FAST };
static const char *PRESETS[] = {"Simple", "Gentle", "Standard", "Fast"};
static const char *MOTIONS[] = {"None", "Slow pan", "Slow zoom", "Breathing"};
static const int SLEEPS[] = {0, 15, 30, 45, 60, 90};
static struct {
  int preset, lo, first, hi, below, motion, fade, sleep, lock;
  float minutes, s0, s1;
} so = {PRE_STANDARD, 1, 2, 10, 0, 0, 1, 0, 1, 5, 8, 1.5f};
static struct {
  int on;
  double ms;      // the session's time so far
  int nst, st_lo[10], st_hi[10];
  int stage;      // (the one last seen: a change is said out loud)
  int *q, qn, qpos, qstage; // the stage's items, shuffled, as positions in shown
  unsigned qof;   // (which list that was)
  uint64_t last_us, saved_us;
  double play_ms; // the slideshow playing: for the sleep timer
} ss;

static void preset(int p) {
  so.preset = p;
  switch (p) {
    case PRE_GENTLE: so.first = 2; so.minutes = 8; so.s0 = 10; so.s1 = 3; so.fade = 1; so.motion = 1; break;
    case PRE_STANDARD: so.first = 2; so.minutes = 5; so.s0 = 8; so.s1 = 1.5f; so.fade = 1; so.motion = 1; break;
    case PRE_FAST: so.first = 2; so.minutes = 2; so.s0 = 4; so.s1 = 0.6f; so.fade = 0; so.motion = 0; break;
  }
}
static unsigned show_dirty_at;
static void show_write(void);
static void show_save(void) { show_dirty_at = frame_no ? frame_no : 1; } // (written a second later: main's loop)
static void show_write(void) {
  show_dirty_at = 0;
  MemF f = {0};
  mf_printf(&f, "%d %d %d %d %d %d %d %d %d %.2f %.2f %.2f\n", so.preset, so.lo, so.first, so.hi, so.below, so.motion, so.fade, so.sleep, so.lock,
          so.minutes, so.s0, so.s1);
  mf_printf(&f, "%d %.0f %lld\n", ss.on, ss.ms, (long long)time(NULL));
  file_save(DATA "/slideshow.txt", &f);
}
static int has_level(int lo, int hi) {
  for (int k = 0; k < nshown; k++) { int l = vault.items[shown[k]].nsfw; if (l >= lo && l <= hi) return 1; }
  return 0;
}
// The stages from the plan: [lo .. first], then each level up to hi; the empty ones left out.
static void make_stages(void) {
  // (the plan's page asks every frame: worked out again only when the levels, the Library's list or
  //  the vault changed, not with a pass over every item for each level, sixty times a second)
  static int k_lo = -1, k_hi, k_first, k_n, k_vgen, k_vn;
  static const int *k_shown;
  if (k_lo == so.lo && k_hi == so.hi && k_first == so.first && k_n == nshown && k_shown == shown && k_vgen == vgen && k_vn == vault.n && ss.nst) return;
  k_lo = so.lo; k_hi = so.hi; k_first = so.first; k_n = nshown; k_shown = shown; k_vgen = vgen; k_vn = vault.n;
  int lo = so.lo < so.hi ? so.lo : so.hi, hi = so.lo < so.hi ? so.hi : so.lo;
  int first = so.first < lo ? lo : so.first > hi ? hi : so.first;
  ss.nst = 0;
  if (has_level(lo, first)) { ss.st_lo[0] = lo; ss.st_hi[0] = first; ss.nst = 1; }
  for (int l = first + 1; l <= hi && ss.nst < 10; l++)
    if (has_level(l, l)) { ss.st_lo[ss.nst] = l; ss.st_hi[ss.nst] = l; ss.nst++; }
}
static double level_ms(void) { return so.minutes * 60000.0; }
static int stage_now(void) {
  if (!ss.on || !ss.nst) return 0;
  int k = (int)(ss.ms / level_ms());
  return k >= ss.nst ? ss.nst - 1 : k;
}
// (as it runs on the screen: slide_bar.c)
static int slide_stop;                      // (stopped with ✕: the session's clock too)
static unsigned lvl_at; static int lvl_was; // (a level just reached: when, and the one before it)
// The next level (0: this is the last, or there's no session), and on to it at once
static int level_next(void) { return ss.on && ss.nst > 0 && stage_now() < ss.nst - 1 ? ss.st_hi[stage_now() + 1] : 0; }
static int level_skip(void) {
  if (!level_next()) return 0;
  ss.ms = (stage_now() + 1) * level_ms() + 1;
  show_save();
  return 1;
}
// The highest level open now (10 with no session, or with the lock off)
static int unlocked_level(void) { return ss.on && so.lock && ss.nst ? ss.st_hi[stage_now()] : 10; }
static int is_locked(int i) {
  // (asked for every card every frame: the level open worked out once a frame)
  static unsigned at = ~0u;
  static int lvl;
  if (at != frame_no) { at = frame_no; lvl = unlocked_level(); }
  return vault.items[i].nsfw > lvl;
}
// ---------- your own presets: the settings as they are, kept under a name (slideshow_presets.txt) ----------
typedef struct { char name[40]; int preset, lo, first, hi, below, motion, fade, sleep, lock, interval, shuffle; float minutes, s0, s1; } MyPre;
#define NMYPRE 4
static MyPre mypre[NMYPRE];
static int nmypre, mypre_loaded, mypre_at = -1;
static void mypre_write(void) {
  MemF f = {0};
  for (int k = 0; k < nmypre; k++) {
    MyPre *m = &mypre[k];
    mf_printf(&f, "%s\t%d %d %d %d %d %d %d %d %d %d %d %.2f %.2f %.2f\n", m->name, m->preset, m->lo, m->first, m->hi, m->below, m->motion, m->fade,
            m->sleep, m->lock, m->interval, m->shuffle, m->minutes, m->s0, m->s1);
  }
  file_save(DATA "/slideshow_presets.txt", &f);
}
static void mypre_load(void) {
  if (mypre_loaded) return;
  mypre_loaded = 1;
  Lines f = kept_lines(DATA "/slideshow_presets.txt");
  char line[256];
  while (nmypre < NMYPRE && line_next(&f, line, sizeof line)) {
    char *t = strchr(line, '\t');
    if (!t) continue;
    *t++ = 0;
    MyPre *m = &mypre[nmypre];
    snprintf(m->name, sizeof m->name, "%s", line);
    if (sscanf(t, "%d %d %d %d %d %d %d %d %d %d %d %f %f %f", &m->preset, &m->lo, &m->first, &m->hi, &m->below, &m->motion, &m->fade, &m->sleep,
               &m->lock, &m->interval, &m->shuffle, &m->minutes, &m->s0, &m->s1) == 14) nmypre++;
  }
  lines_end(&f);
}
static void mypre_save(const char *name) {
  mypre_load();
  if (!name || !name[0]) return;
  int k = nmypre < NMYPRE ? nmypre++ : NMYPRE - 1; // (full: the last one replaced)
  MyPre *m = &mypre[k];
  snprintf(m->name, sizeof m->name, "%s", name);
  for (char *p = m->name; *p; p++) if (*p == '\t' || *p == '\n') *p = ' ';
  m->preset = so.preset; m->lo = so.lo; m->first = so.first; m->hi = so.hi; m->below = so.below; m->motion = so.motion; m->fade = so.fade;
  m->sleep = so.sleep; m->lock = so.lock; m->minutes = so.minutes; m->s0 = so.s0; m->s1 = so.s1; m->interval = cfg.interval; m->shuffle = cfg.shuffle;
  mypre_write();
  mypre_at = k;
  sfx(SFX_SAVED);
  say("Kept as one of yours");
}
static void mypre_use(int k) {
  if (k < 0 || k >= nmypre) return;
  if (ss.on) { say("End the session to change its kind"); return; }
  MyPre *m = &mypre[k];
  so.preset = m->preset; so.lo = m->lo; so.first = m->first; so.hi = m->hi; so.below = m->below; so.motion = m->motion; so.fade = m->fade;
  so.sleep = m->sleep; so.lock = m->lock; so.minutes = m->minutes; so.s0 = m->s0; so.s1 = m->s1;
  if (m->interval >= 2 && m->interval <= 60) cfg.interval = m->interval;
  cfg.shuffle = m->shuffle != 0;
  cfg_save(); show_save();
  mypre_at = k;
  sfx(SFX_TOGGLE);
}
static void mypre_delete(int k) {
  if (k < 0 || k >= nmypre) return;
  memmove(mypre + k, mypre + k + 1, (nmypre - k - 1) * sizeof *mypre);
  nmypre--;
  mypre_at = -1;
  mypre_write();
  sfx(SFX_DELETE);
  say("Taken out of yours");
}
static void show_load(void) {
  FILE *f = app_open(DATA "/slideshow.txt", "r");
  if (!f) return;
  int on = 0;
  double ms = 0;
  long long seen = 0;
  if (fscanf(f, "%d %d %d %d %d %d %d %d %d %f %f %f", &so.preset, &so.lo, &so.first, &so.hi, &so.below, &so.motion, &so.fade, &so.sleep, &so.lock,
             &so.minutes, &so.s0, &so.s1) == 12 &&
      fscanf(f, "%d %lf %lld", &on, &ms, &seen) == 3 && on && time(NULL) - seen < 6 * 3600) {
    ss.on = 1;
    ss.ms = ms;
  }
  fclose(f);
  if (so.preset < 0 || so.preset > 3) so.preset = PRE_STANDARD;
  if (so.lo < 1 || so.lo > 10) so.lo = 1;
  if (so.hi < 1 || so.hi > 10) so.hi = 10;
  if (so.first < 1 || so.first > 10) so.first = 2;
  if (so.minutes < 0.5f || so.minutes > 120) so.minutes = 5;
  if (so.s0 < 0.5f || so.s0 > 120) so.s0 = 8;
  if (so.s1 < 0.3f || so.s1 > 120) so.s1 = 1.5f;
  if (so.motion < 0 || so.motion > 3) so.motion = 0;
  if (so.sleep < 0 || so.sleep > 5) so.sleep = 0;
  ss.stage = -1;
}
static void show_opened(void) { ss.nst = 0; ss.qn = 0; ss.qstage = -1; }
static void session_end(const char *why) {
  ss.on = 0;
  ss.ms = 0;
  ss.qn = 0;
  show_save();
  if (why) say(why);
}
static void session_start(void) {
  make_stages();
  if (!ss.nst) { sfx_nope(); say("Nothing in the Library at these levels"); return; }
  ss.on = 1;
  ss.ms = 0;
  ss.stage = -1;
  ss.qn = 0;
  ss.qstage = -1;
  show_save();
}
// Seconds for the slide now: from the start's to the end's, gentle at first (the PC's "accel")
static float pace_now(void) {
  if (!ss.on || !ss.nst) return (float)cfg.interval;
  double p = ss.ms / (ss.nst * level_ms());
  if (p > 1) p = 1;
  return so.s0 + (so.s1 - so.s0) * (float)(p * p);
}
// The next slide, as a position in shown: the stage's items, shuffled, round and round (-1: none)
static int session_pick(int now_k) {
  int k = stage_now();
  if (nshown < 1) return -1;
  // (its places are in what's shown: another list, another order)
  const unsigned of = (((unsigned)nshown * 31u + shown[0]) * 31u + shown[nshown / 2]) * 31u + shown[nshown - 1];
  if (ss.qof != of) { ss.qof = of; ss.qn = 0; }
  if (ss.qstage != k || ss.qpos >= ss.qn) {
    free(ss.q);
    ss.q = malloc((nshown + 1) * sizeof *ss.q);
    ss.qn = ss.qpos = 0;
    ss.qstage = k;
    if (!ss.q) return -1;
    int lo = so.below ? 1 : ss.st_lo[k], hi = ss.st_hi[k];
    for (int n = 0; n < nshown; n++) { int l = vault.items[shown[n]].nsfw; if (l >= lo && l <= hi) ss.q[ss.qn++] = n; }
    for (int n = ss.qn - 1; n > 0; n--) { int j = rnd() % (n + 1), t = ss.q[n]; ss.q[n] = ss.q[j]; ss.q[j] = t; }
    if (ss.qn > 1 && ss.q[0] == now_k) { int t = ss.q[0]; ss.q[0] = ss.q[ss.qn - 1]; ss.q[ss.qn - 1] = t; } // (no instant repeat)
  }
  return ss.qn ? ss.q[ss.qpos++] : -1;
}
// Once a frame: the session's clock (only while the app is open), the level reached, the sleep timer.
// Returns 1 when the sleep timer ran out (the slideshow stops).
static int show_tick(int playing) {
  uint64_t now = sceKernelGetProcessTimeWide();
  uint64_t d = ss.last_us ? now - ss.last_us : 0;
  ss.last_us = now;
  if (d > 1000000) d = 1000000; // (asleep, or a long load: not counted)
  ss.play_ms = playing ? ss.play_ms + d / 1000.0 : 0;
  if (ss.on) {
    if (!(playing && slide_stop)) ss.ms += d / 1000.0;
    if (!ss.nst) make_stages();
    int k = stage_now();
    if (k != ss.stage) {
      if (ss.stage >= 0 && ss.stage < ss.nst) {
        char m[64];
        if (ss.st_lo[k] == ss.st_hi[k]) snprintf(m, sizeof m, "Level %d unlocked", ss.st_hi[k]);
        else snprintf(m, sizeof m, "Levels %d to %d", ss.st_lo[k], ss.st_hi[k]);
        sfx(SFX_MORE);
        if (playing) { lvl_at = now_at(); lvl_was = ss.st_hi[ss.stage]; } else say(m); // (over a slide it's shown, not said)
      }
      ss.stage = k;
    }
    if (now - ss.saved_us > 10000000) { ss.saved_us = now; show_save(); }
    // (the plan's whole time gone by: said at once, wherever the app is)
    static int told_done;
    if (ss.nst && ss.ms >= ss.nst * level_ms()) { if (!told_done) { told_done = 1; sfx(SFX_MORE); say("The session's plan is done \u00b7 the last level carries on"); } }
    else told_done = 0;
  }
  if (playing && so.sleep && ss.play_ms > SLEEPS[so.sleep] * 60000.0) { ss.play_ms = 0; return 1; }
  return 0;
}

// ---------- the Slideshow tab: the plan ----------

// The slideshow's page: on the left a card of what it will show (a few of the pictures, the kind,
// the levels as a bar, where the session is) with Start under it; on the right its settings as tiles,
// two across, each its name small and its value big with ‹ › either side. ↑↓ go through the tiles
// (Kind first, Start last), ←→ change one, ✕ or START starts; a tap on a tile's left or right half
// changes it down or up, a tap on a kind picks it.
static void draw_show_plan(void) {
  int levels = so.preset != PRE_SIMPLE;
  if (levels) make_stages();
  // --- the tiles ---
  enum { R_PRESET, R_FROM, R_FIRST, R_TO, R_MIN, R_PACE, R_MIX, R_INTERVAL, R_SHUFFLE, R_MOTION, R_FADE, R_SLEEP };
  struct { const char *name, *icon; char value[40]; int id; } t[12];
  int n = 0;
#define TILE(nm, ic, id_, ...) do { t[n].name = nm; t[n].icon = ic; t[n].id = id_; snprintf(t[n].value, sizeof t[n].value, __VA_ARGS__); n++; } while (0)
  if (levels) {
    TILE("Levels", "sliders", R_FROM, "%d to %d", so.lo, so.hi);
    TILE("First stage", "tag", R_FIRST, "up to %d", so.first);
    TILE("Each level", "refresh", R_MIN, "%g min", so.minutes);
    TILE("Each slide", "play", R_PACE, "%g → %g s", so.s0, so.s1);
    TILE("Show", "photos", R_MIX, "%s", so.below ? "It and below" : "That level");
  } else {
    TILE("Each picture", "refresh", R_INTERVAL, "%d s", cfg.interval);
    TILE("Order", "sort", R_SHUFFLE, "%s", cfg.shuffle ? "Shuffled" : "In order");
  }
  TILE("Motion", "image", R_MOTION, "%s", MOTIONS[so.motion]);
  TILE("Fade", "film", R_FADE, "%s", so.fade ? "On" : "Off");
  if (so.sleep) TILE("Sleep timer", "info", R_SLEEP, "%d min", SLEEPS[so.sleep]);
  else TILE("Sleep timer", "info", R_SLEEP, "Off");
#undef TILE
  // focus: 0 the kind, 1..n the tiles, n + 1 Start
  int nf = n + 2;
  if (plan_sel >= nf) plan_sel = nf - 1;
  if (plan_sel < 0) plan_sel = 0;

  // (the tiles come up one after another as the page is opened, and as its kind has other ones)
  static unsigned page_seen, tiles_at; static int tiles_of = -1; static vita2d_texture *tiles_was;
  if (fresh(&page_seen)) { tiles_at = now_at(); tiles_was = NULL; }
  else if (tiles_of != levels) { tiles_was = grab_rows(18, H - BAR); tiles_at = now_at(); }
  tiles_of = levels;

  // --- the left card ---
  const int cx = 24, cy = 18, cw = 400, ch = H - BAR - 30;
  rrect(cx, cy, cw, ch, 22, SURF);
  // a mosaic of what's in it: a few of the pictures shown (their thumbnails, when made). Every few seconds one of
  // the three goes over into the next one along
  {
    enum { MH = 138, EACH = 200 };
    static int step[3] = {0, 1, 2}, from[3] = {-1, -1, -1}, next = 3; static unsigned at[3];
    #define SHOW_ITEM(s) (nshown > 0 ? shown[(int)((long long)(s) * 7 % nshown)] : -1)
    if (nshown > 3 && !eco_on) {
      const int coming = SHOW_ITEM(next), k = next % 3;
      if (thumb_of(coming) && every(EACH)) { from[k] = step[k]; step[k] = next++; at[k] = now_at(); }
    }
    for (int k = 0; k < 3; k++) {
      const float w = (cw - 24 - 16) / 3.0f, x = cx + 12 + k * (w + 8), u = cv_soft(run(at[k], 50));
      vita2d_texture *th = k < nshown ? thumb_of(SHOW_ITEM(step[k])) : NULL, *was = u < 1 && from[k] >= 0 && nshown > 3 ? thumb_of(SHOW_ITEM(from[k])) : NULL;
      if (was && th) draw_cover(was, x, cy + 12, w, MH, RGBA(255, 255, 255, 255));
      if (th) draw_cover(th, x, cy + 12, w, MH, RGBA(255, 255, 255, was ? (int)(255 * u) : 255));
      else rrect(x, cy + 12, w, MH, 12, with_alpha(k & 1 ? ACC2 : ACC, 50));
    }
    { // (asked for as the page comes up: the three, then the next. They were only there if the Library had shown them)
      int want[4], n = 0;
      for (int k = 0; k < 3 && k < nshown; k++) thumb_ask(SHOW_ITEM(step[k]), (cw - 40) / 3.0f, MH, want, &n, 4);
      if (nshown > 3 && !eco_on) thumb_ask(SHOW_ITEM(next), (cw - 40) / 3.0f, MH, want, &n, 4);
      ask_thumbs(want, n);
    }
    #undef SHOW_ITEM
    grad(cx + 12, cy + 12 + MH - 60, cw - 24, 60, SURF, 0, 255, 0);
    // the play mark over it
    SOFT(1);
    circle(cx + cw / 2, cy + 12 + MH / 2, 30 + (eco_on ? 0 : wave(0.05f, 0)), RGBA(0, 0, 0, 140));
    vc_tri(cx + cw / 2 - 2, cy + 12 + MH / 2, 15, TEXT); // (its triangle centred in the disc)
  }
  // the kinds, as a segmented control
  // (half as tall again as it was, each kind with its icon over its name; the glass slides to the one
  //  picked and its icon pops)
  static const char *const PRESET_IC[4] = {"photos", "hourglass", "sliders", "flame"};
  const int SEG_H = 54;
  int ky = cy + 162, segw = cw - 24, sw4 = segw / 4;
  static Slide seg; static unsigned seg_at; static int seg_was = -1;
  if (seg_was != so.preset) { if (seg_was >= 0) seg_at = now_at(); seg_was = so.preset; }
  rrect(cx + 12, ky, segw, SEG_H, 20, SURF2);
  { SOFT(slide_to(&seg, cx + 12 + 3 + so.preset * sw4, sw4 - 6)); glass(seg.l.x, ky + 3, seg.r.x - seg.l.x, SEG_H - 6, 0); }
  for (int k = 0; k < 4; k++) {
    const float icx = cx + 12 + k * sw4 + sw4 / 2.0f, lit = on_off(key_of(53, k, 1), k == so.preset);
    icon_pop(PRESET_IC[k], icx, ky + 20, (1 + 0.15f * lit) * (k == so.preset ? 2 - pop_sc_at(seg_at) : 1), mix_col(DIM, ACC, lit));
    text_center((int)icx, ky + 45, mix_col(DIM, TEXT, lit), 14, PRESETS[k]);
    if (hit(cx + 12 + k * sw4, ky, sw4, SEG_H) && k != so.preset) {
      if (ss.on) say("End the session to change its kind");
      else { sfx(SFX_TOGGLE); preset(k); show_save(); }
      plan_sel = 0;
    }
  }
  Rect chosen = {cx + 12, ky, segw, SEG_H}; float chosen_r = 20; // (where the ring goes: drawn last, or what's drawn after it cuts it as it goes over)
  ky += SEG_H - 36; // (what's under it, moved down as much)
  // what it will do, or where the session is
  char status[160];
  if (ss.on && ss.nst) {
    int k = stage_now();
    double left = (k + 1) * level_ms() - ss.ms;
    if (k < ss.nst - 1) snprintf(status, sizeof status, "Level %d reached · the next in %d:%02d", ss.st_hi[k], (int)(left / 60000), (int)(left / 1000) % 60);
    else snprintf(status, sizeof status, "The last level, %d", ss.st_hi[k]);
  } else if (levels) snprintf(status, sizeof status, "%d %s · %d min · %.1f s down to %.1f s", ss.nst, ss.nst == 1 ? "stage" : "stages", (int)(ss.nst * so.minutes + 0.5f), so.s0, so.s1);
  else snprintf(status, sizeof status, "Everything in the Library · %d s each", cfg.interval);
  text_fit(cx + 16, ky + 64, DIM, 15, status, cw - 32);
  // the levels: ten segments, those in the plan lit, those passed full, the one now filling
  if (levels) {
    int k = ss.on ? stage_now() : -1;
    float p = ss.on ? (float)((ss.ms - k * level_ms()) / level_ms()) : 0;
    if (p > 1) p = 1;
    float lx = cx + 16, lw = (cw - 32 - 9 * 4) / 10.0f, ly = ky + 80;
    for (int l = 1; l <= 10; l++) {
      float x = lx + (l - 1) * (lw + 4);
      int in_plan = 0;
      for (int s2 = 0; s2 < ss.nst; s2++) if (l >= ss.st_lo[s2] && l <= ss.st_hi[s2]) in_plan = 1;
      int passed = ss.on && l < ss.st_lo[k], now = ss.on && l >= ss.st_lo[k] && l <= ss.st_hi[k];
      const float lit = follow_from(key_of(53, l, 2), 0, in_plan, 0.14f + 0.02f * (10 - l)); // (they light up from the left as the plan has them)
      rrect(x, ly, lw, 22, 6, with_alpha(SURF2, (int)(80 + 175 * lit)));
      if (passed) rrect(x, ly, lw, 22, 6, with_alpha(ACC, 160));
      if (now) { SOFT(1); rrect(x, ly, lw * follow(key_of(53, l, 3), p < 0.3f ? 0.3f : p), 22, 6, ACC); }
      char b[4];
      snprintf(b, sizeof b, "%d", l);
      text_center((int)(x + lw / 2), (int)ly + 16, mix_col(FAINT, TEXT, lit), 12, b);
    }
  }
  // what the kind is, in a few words, and how much there is
  {
    static const char *const ABOUT[] = {
      "Everything, at one pace.",
      "A slow climb: 8 min a level.",
      "A steady climb: 5 min a level.",
      "A quick climb: 2 min a level.",
    };
    int y = text_wrap(cx + 16, ky + (levels ? 128 : 92), FAINT, 14, ABOUT[so.preset], cw - 32, 20);
    char cnt[64];
    snprintf(cnt, sizeof cnt, "%d in the Library now", nshown);
    if (y < cy + ch - 112) text(cx + 16, y + 4, DIM, 14, cnt); // (above the row of yours)
  }
  // Start (or carry on), and end the session
  const char *go = ss.on && levels ? "▶  Carry on" : "▶  Start";
  const int SB_H = 48; // (the start button: a tenth bigger than it was)
  int bw = ss.on ? (cw - 24 - 10) / 2 : cw - 24, by = cy + ch - 60;
  // yours: the settings kept under a name (R keeps them, L goes round them; held: let go of one)
  {
    mypre_load();
    int px = cx + 12, py = by - 42;
    text(px, py + 21, FAINT, 13, "Mine");
    px += text_w(13, "Mine") + 10;
    for (int k = 0; k < nmypre; k++) {
      int pw = text_w(14, mypre[k].name) + 26;
      if (pw > 120) pw = 120;
      if (px + pw > cx + cw - 70) break;
      if (k == mypre_at) glass(px, py + 2, pw, 30, 0); else rrect(px, py + 2, pw, 30, 10, SURF2);
      text_fit(px + 13, py + 22, k == mypre_at ? TEXT : DIM, 14, mypre[k].name, pw - 20);
      if (in.touching && !in.moved && just(in.down_frame, 40) && in.down_x >= px && in.down_x < px + pw && in.down_y >= py && in.down_y < py + 32) { mypre_delete(k); touch_used(); in.moved = 1; break; }
      if (hit(px, py + 2, pw, 30)) mypre_use(k);
      px += pw + 6;
    }
    int aw = text_w(14, "+ Save") + 24;
    rrect(px, py + 2, aw, 30, 10, mix_col(with_alpha(SURF2, 255), ACC, 0.15f));
    text(px + 12, py + 22, ACC, 14, "+ Save");
    if ((hit(px, py + 2, aw, 30) || (in.pressed & SCE_CTRL_RTRIGGER)) && !ime_open) { char d[24]; snprintf(d, sizeof d, "Mine %d", nmypre + 1); ime_start(19, "A name for these settings", d, 0); }
    if ((in.pressed & SCE_CTRL_LTRIGGER) && nmypre) mypre_use((mypre_at + 1) % nmypre);
  }
  { // (the start button: a glowing pill that breathes, a shine running across it now and then, pressed in
    //  under a finger)
    const int bx = cx + 12, pressed = in.touching && in.tx >= bx && in.tx < bx + bw && in.ty >= by && in.ty < by + SB_H;
    const float pulse = 0.5f + 0.5f * wave(0.07f, 0), dn = on_off(key_of(53, 1, 4), pressed);
    { SOFT(1); rrect(bx - 5 - pulse * 3, by - 5 - pulse * 3, bw + 10 + pulse * 6, SB_H + 10 + pulse * 6, (SB_H + 10) / 2, with_alpha(ACC, (int)(40 + 40 * pulse))); }
    GROUP(0, 0, sink(key_of(53, 2, 4), pressed), bx + bw / 2, by + SB_H / 2, 1);
    rrect(bx, by + 3, bw, SB_H, SB_H / 2, RGBA(0, 0, 0, 70));
    rrect(bx, by, bw, SB_H, SB_H / 2, mix_col(ACC, RGBA(0, 0, 0, 255), 0.15f * dn));
    sheen(bx, by, bw, SB_H, SB_H / 2.0f, 1, 0.6f, 48 - (int)(24 * dn)); // (a glassy top)
    // (the shine: a slanted band sweeping the whole button quickly, every two seconds or so)
    const float sh = drift(9, bw + 900) - 60;
    if (sh > -60 && sh < bw + 20) {
      CLIP(bx + 10, by, bx + bw - 10, by + SB_H);
      const float lean_ = SB_H * 0.6f;
      ribbon((Rib[2]){{bx + sh + 13 + lean_, by, 1, 0, 13}, {bx + sh + 13, by + SB_H, 1, 0, 13}}, 2, RGBA(255, 255, 255, 70));
      ribbon((Rib[2]){{bx + sh + 36 + lean_, by, 1, 0, 4}, {bx + sh + 36, by + SB_H, 1, 0, 4}}, 2, RGBA(255, 255, 255, 45));
    }
    text_center(bx + bw / 2, by + 32, RGBA(20, 12, 16, 255), 21, go);
  }
  if (plan_sel == nf - 1) { chosen = (Rect){cx + 12, by, bw, SB_H}; chosen_r = SB_H / 2; }
  int start = hit(cx + 12, by, bw, SB_H);
  if (ss.on) {
    { // (pink liquid glass: rose under, a sheen on its top half, a soft rim)
      enum { pd = 0 };
      const int ex = cx + 22 + bw, pressed = in.touching && in.tx >= ex && in.tx < ex + bw && in.ty >= by && in.ty < by + SB_H;
      GROUP(0, 0, sink(key_of(53, 3, 4), pressed), ex + bw / 2, by + SB_H / 2, 1);
      rrect(ex, by + 3, bw, SB_H, SB_H / 2, RGBA(0, 0, 0, 80));
      rrect(ex, by + pd, bw, SB_H, SB_H / 2, RGBA(214, 96, 136, 225));
      sheen(ex, by + pd, bw, SB_H, SB_H / 2, 1, 0.6f, pressed ? 60 : 110);
      rrect(ex + 10, by + SB_H - 6 + pd, bw - 20, 2, 1, RGBA(255, 255, 255, 70));
      // (its button as on the pad: a black disc with the pink square in it)
      int tw2 = text_w(16, "End session"), gx2 = ex + bw / 2 - (tw2 + 34) / 2;
      text(gx2, by + 30 + pd, RGBA(255, 255, 255, 255), 16, "End session");
      float qx = gx2 + tw2 + 22, qy = by + SB_H / 2.0f + pd;
      circle(qx, qy + 1.5f, 14, RGBA(0, 0, 0, 90));
      circle(qx, qy, 13, RGBA(24, 24, 28, 255));
      circle(qx, qy, 13, RGBA(255, 255, 255, 22));
      { unsigned pk = RGBA(236, 140, 206, 255); float h = 6.2f, th = 1.7f; // (the square's own pink, an outline)
        rrect(qx - h, qy - h, 2 * h, th, 0.8f, pk); rrect(qx - h, qy + h - th, 2 * h, th, 0.8f, pk);
        rrect(qx - h, qy - h, th, 2 * h, 0.8f, pk); rrect(qx + h - th, qy - h, th, 2 * h, 0.8f, pk); }
    }
    if (hit(cx + 22 + bw, by, bw, SB_H)) { sfx(SFX_CLOSE); session_end("Session ended"); }
  }

  // --- the tiles, two across ---
  const int gx = cx + cw + 16, gw = W - 24 - gx, tw = (gw - 12) / 2;
  int rows = (n + 1) / 2, th = (ch - (rows - 1) * 12) / rows;
  if (th > 104) th = 104;
  int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
  int tapped = -1, tap_d = 0;
  static unsigned pop_at[16][2]; // (a − or + just used, by a tap or ←→: its ring and bounce)
  old_part(&tiles_was, run(tiles_at, 16), 0, gx, cy, gw, ch);
  for (int k = 0; k < n; k++) {
    int x = gx + (k % 2) * (tw + 12), y = cy + (k / 2) * (th + 12);
    int on = plan_sel == k + 1;
    const float e = cv_out3(run(tiles_at + (unsigned)(k * 2), 18)), lit = on_off(key_of(53, k, 5), on);
    GROUP(0, 16 * (1 - e), 1, 0, 0, e);
    rrect(x, y, tw, th, 18, mix_col(SURF, SURF2, lit));
    circle(x + 30, y + 30, 16, with_alpha(ACC, (int)(60 + 195 * lit)));
    icon(t[k].icon, x + 30, y + 30, mix_col(ACC, RGBA(20, 12, 16, 255), lit));
    text(x + 56, y + 37, TEXT, 17, t[k].name); // (its name: big enough to read at a glance)
    { int vs = th > 90 ? 24 : 20; while (vs > 14 && text_w(vs, t[k].value) > tw - 112) vs -= 2; // (a long value made smaller to fit whole, not cut)
      if (text_w(vs, t[k].value) <= tw - 112) roll_text(key_of(53, t[k].id, 6), x + 18, y + th - 20, TEXT, vs, t[k].value, 0); // (changed, it rolls on)
      else text_fit(x + 18, y + th - 20, TEXT, vs, t[k].value, tw - 112); }
    // two round glass buttons to change it, big enough for a thumb: − and + (‹ › for a choice)
    int numeric = t[k].id == R_FROM || t[k].id == R_FIRST || t[k].id == R_MIN || t[k].id == R_PACE || t[k].id == R_INTERVAL || t[k].id == R_SLEEP;
    for (int b = 0; b < 2; b++) {
      const float bcx = x + tw - 74 + b * 46, bcy = y + th - 28, r = 19;
      const int pressed = in.touching && hypotf(in.tx - bcx, in.ty - bcy) < r + 8;
      if (in.tap && hypotf(in.tap_x - bcx, in.tap_y - bcy) < 19 + 10) pop_at[k & 15][b] = now_at();
      pop_ring_at(pop_at[k & 15][b], bcx, bcy, r, ACC); // (a ring spreading out; squeezed, then a bounce)
      GROUP(0, 0, sink(key_of(53, 20 + k * 2 + b, 5), pressed) * pop_sc_at(pop_at[k & 15][b]), bcx, bcy, 1);
      circle(bcx, bcy + 1.5f, r, RGBA(0, 0, 0, 70));
      circle(bcx, bcy, r, pressed ? with_alpha(ACC, 200) : mix_col(SURF2, ACC, 0.10f + 0.20f * lit));
      gloss(bcx, bcy, r, with_alpha(TEXT, pressed ? 70 : 36)); // (light from above)
      unsigned gc = pressed ? RGBA(20, 12, 16, 255) : mix_col(DIM, TEXT, lit);
      if (numeric) text_center((int)bcx, (int)bcy + 8, gc, 22, b ? "+" : "−");
      else icon(b ? "chev_r" : "chev_l", bcx, bcy, gc);
      if (in.tap && hypotf(in.tap_x - bcx, in.tap_y - bcy) < r + 10) { tapped = k; tap_d = b ? 1 : -1; in.tap = 0; }
    }
    if (on) { chosen = (Rect){x, y, tw, th}; chosen_r = 18; }
    if (hit(x, y, tw, th)) { tapped = k; tap_d = in.tap_x < x + tw / 2 ? -1 : 1; } // (the rest of the tile, as before)
  }
  focus_ring_box(chosen.x, chosen.y, chosen.w, chosen.h, chosen_r);
  if (tapped >= 0) { plan_sel = tapped + 1; d = tap_d; }
  if (d && plan_sel >= 1 && plan_sel <= n) pop_at[(plan_sel - 1) & 15][d > 0] = now_at(); // (←→ too, not only a tap)

  // --- the buttons ---
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_DOWN) plan_sel = (plan_sel + 1) % nf;
  if (in.pressed & SCE_CTRL_UP) plan_sel = (plan_sel + nf - 1) % nf;
  if (d && plan_sel == 0) {
    if (ss.on) say("End the session to change its kind");
    else { sfx(SFX_TOGGLE); preset((so.preset + d + 4) % 4); show_save(); }
  } else if (d && plan_sel >= 1 && plan_sel <= n) {
    sfx(SFX_TOGGLE);
    switch (t[plan_sel - 1].id) {
      case R_FROM: if (ss.on) { say("These stay until the session ends"); break; }
                   if (in.now & SCE_CTRL_RTRIGGER) so.hi = (so.hi + d + 9) % 10 + 1; else so.lo = (so.lo + d + 9) % 10 + 1;
                   if (so.hi < so.lo) so.hi = so.lo;
                   break;
      case R_FIRST: if (!ss.on) so.first = (so.first + d + 9) % 10 + 1; break;
      case R_MIN: so.minutes += d * (so.minutes >= 10 ? 5 : so.minutes >= 2 ? 1 : 0.5f); if (so.minutes < 0.5f) so.minutes = 60; if (so.minutes > 60) so.minutes = 0.5f; break;
      case R_PACE:
        if (in.now & SCE_CTRL_RTRIGGER) { so.s1 += d * 0.5f; if (so.s1 < 0.5f) so.s1 = 10; if (so.s1 > 10) so.s1 = 0.5f; }
        else { so.s0 += d; if (so.s0 < 1) so.s0 = 30; if (so.s0 > 30) so.s0 = 1; }
        break;
      case R_MIX: so.below = !so.below; ss.qn = 0; break;
      case R_INTERVAL: cfg.interval = cfg.interval + d * (cfg.interval >= 10 ? 5 : 1); if (cfg.interval > 60) cfg.interval = 2; if (cfg.interval < 2) cfg.interval = 60; cfg_save(); break;
      case R_SHUFFLE: cfg.shuffle = !cfg.shuffle; cfg_save(); break;
      case R_MOTION: so.motion = (so.motion + d + 4) % 4; break;
      case R_FADE: so.fade = !so.fade; break;
      case R_SLEEP: so.sleep = (so.sleep + d + 6) % 6; break;
    }
    show_save();
  }
  // a hint for the two-ended ones
  int fid = plan_sel >= 1 && plan_sel <= n ? t[plan_sel - 1].id : -1;
  if (fid == R_FROM) text(gx, H - BAR - 2, FAINT, 13, "←→ the first level  ·  hold R: the last one");
  else if (fid == R_PACE) text(gx, H - BAR - 2, FAINT, 13, "←→ the first slides  ·  hold R: the last ones");
  if ((in.pressed & SCE_CTRL_SQUARE) && ss.on) { sfx(SFX_CLOSE); session_end("Session ended"); }
  if ((in.pressed & SCE_CTRL_CROSS) || (in.pressed & SCE_CTRL_START) || start) {
    if (!nshown) { sfx_nope(); say("No pictures, GIFs or short clips to show"); }
    else if (levels) {
      if (!ss.on) session_start();
      if (ss.on) {
        int k = session_pick(-1);
        if (k >= 0) { sfx(SFX_SLIDESHOW); open_viewer(k, 1); }
        else { sfx_nope(); say("Nothing at this level in the Library"); }
      }
    } else {
      sfx(SFX_SLIDESHOW);
      open_viewer(cfg.shuffle ? (int)(rnd() % nshown) : 0, 1);
    }
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_TAB); screen = S_SETTINGS; set_sel = 0; }
  draw_bar();
}
