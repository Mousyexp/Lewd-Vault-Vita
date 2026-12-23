// Milestones and achievements.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- milestones: a card the first time each is reached ----------
// (the 1st, 10th and 50th thing saved, and the achievements Your stats keeps for 100, 1,000 and the
//  streaks: each one, the first time it's reached, a glass card with its badge and a burst of confetti.
//  Once ever: cfg.cel keeps which were shown. What a vault had before it was opened, or before there were
//  cards, is marked, not shown: only a milestone reached now is celebrated)
static void icon_pop(const char *name, float cx, float cy, float sc, unsigned col);
static int streak_was; // (the longest streak before this start's day was counted)
#define CEL_SEEDED (1 << 30)
// ---- the achievements: one list for Your stats and for the cards (a bit of cfg.cel each, in this order:
//      the first seven are the milestones there were before, kept where they were) ----
enum { AST_N, AST_STREAK, AST_VIEWS, AST_HEARTS, AST_HOURS, AST_CATS, AST_SEEN, AST_VIDS, AST_COMICS, AST_TAGS, AST_HOSTS, AST_OWL, AST_COUNT };
enum { FX_HEARTBEAT, FX_CONFETTI, FX_RIPPLES, FX_FAN, FX_STACK, FX_ORBIT, FX_FIREWORKS, FX_BLINK, FX_HEARTS, FX_SAND,
       FX_TAGS, FX_SWEEP, FX_NIGHT, FX_STARS, FX_PAGES, FX_RADAR, FX_FILM };
static const struct { const char *ic, *name, *what, *kick, *sub; int stat, goal, page, fx; } ACH[] = {
  {"sec_heart", "First save", "Put something in the vault", "FIRST SAVE", "The vault has begun", AST_N, 1, 1, FX_HEARTBEAT},
  {"photos", "Ten in the vault", "", "MILESTONE", "Next up: Collector, at 100", AST_N, 10, 0, FX_CONFETTI},
  {"stack", "Fifty in the vault", "", "MILESTONE", "Halfway to Collector", AST_N, 50, 0, FX_RIPPLES},
  {"photos", "Collector", "100 in the vault", "ACHIEVEMENT", "A hundred in the vault", AST_N, 100, 1, FX_FAN},
  {"stack", "Hoarder", "1,000 in the vault", "ACHIEVEMENT", "A thousand in the vault", AST_N, 1000, 1, FX_STACK},
  {"history", "A week in a row", "Opened 7 days running", "ACHIEVEMENT", "Opened seven days running", AST_STREAK, 7, 1, FX_ORBIT},
  {"sparkle", "A month in a row", "Opened 30 days running", "ACHIEVEMENT", "Opened thirty days running", AST_STREAK, 30, 1, FX_FIREWORKS},
  {"eye", "Regular", "1,000 times opened", "ACHIEVEMENT", "A thousand times opened", AST_VIEWS, 1000, 1, FX_BLINK},
  {"heart", "Big heart", "100 hearts given", "ACHIEVEMENT", "A hundred hearts given", AST_HEARTS, 100, 1, FX_HEARTS},
  {"hourglass", "Ten hours", "10 hours spent looking", "ACHIEVEMENT", "Ten hours spent looking", AST_HOURS, 10, 1, FX_SAND},
  {"tag", "Organised", "10 categories", "ACHIEVEMENT", "Ten categories made", AST_CATS, 10, 1, FX_TAGS},
  {"check", "Seen it all", "Everything opened once (50+ items)", "ACHIEVEMENT", "Every single one opened", AST_SEEN, 0, 1, FX_SWEEP},
  {"moon", "Night owl", "Opened between midnight and 5", "ACHIEVEMENT", "Still up? So is the vault", AST_OWL, 1, 1, FX_NIGHT},
  {"star", "Curator", "50 different tags", "ACHIEVEMENT", "Fifty different tags", AST_TAGS, 50, 1, FX_STARS},
  {"book", "Bookworm", "10 comics in the vault", "ACHIEVEMENT", "Ten comics on the shelf", AST_COMICS, 10, 1, FX_PAGES},
  {"compass", "Explorer", "Saved from 5 different sites", "ACHIEVEMENT", "Five sites explored", AST_HOSTS, 5, 1, FX_RADAR},
  {"film", "Film buff", "50 videos in the vault", "ACHIEVEMENT", "Fifty videos in the vault", AST_VIDS, 50, 1, FX_FILM},
};
#define NACH ((int)(sizeof ACH / sizeof ACH[0]))
static double ach_v[AST_COUNT]; static int ach_seen_goal = 50;
// (the numbers they're measured by: worked out over the whole vault, so only when it changed, and not
//  more than every second and a half)
static unsigned ach_set_put(unsigned *set, int cap, unsigned h) { // (1: new to the set)
  h = h ? h : 1;
  for (int i = 0; i < cap; i++) { unsigned *s = &set[(h + i) & (cap - 1)]; if (*s == h) return 0; if (!*s) { *s = h; return 1; } }
  return 0;
}
static unsigned ach_hash(const char *s, size_t n) { unsigned h = 2166136261u; for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)tolower((unsigned char)s[i])) * 16777619u; return h; }
static void ach_compute(void) {
  memset(ach_v, 0, sizeof ach_v);
  ach_v[AST_STREAK] = cfg.streak_best; ach_v[AST_OWL] = cfg.owl;
  ach_seen_goal = 50;
  if (!loaded_vault) return;
  static unsigned tagset[4096], colset[1024], hostset[256];
  memset(tagset, 0, sizeof tagset); memset(colset, 0, sizeof colset); memset(hostset, 0, sizeof hostset);
  int never = 0;
  ach_v[AST_N] = vault.n; ach_v[AST_CATS] = vault.ncats;
  for (int k = 0; k < vault.nviews; k++) { ach_v[AST_VIEWS] += vault.views[k].views; ach_v[AST_HEARTS] += vault.views[k].likes; ach_v[AST_HOURS] += vault.views[k].seconds / 3600.0; }
  for (int i = 0; i < vault.n; i++) {
    const LvItem *it = &vault.items[i];
    if (!lv_views_of(&vault, it)) never++;
    if (vault.hot[i].kind == LV_VIDEO) ach_v[AST_VIDS]++;
    else if (it->collection && it->collection[0]) ach_v[AST_COMICS] += ach_set_put(colset, 1024, ach_hash(it->collection, strlen(it->collection)));
    for (const char *t = it->tags; t && *t;) {
      while (*t == ' ') t++;
      size_t l = strcspn(t, " ");
      if (l) ach_v[AST_TAGS] += ach_set_put(tagset, 4096, ach_hash(t, l));
      t += l;
    }
    const char *u = it->source ? strstr(it->source, "://") : NULL;
    if (u) { u += 3; if (!strncmp(u, "www.", 4)) u += 4; size_t l = strcspn(u, "/:?#"); if (l) ach_v[AST_HOSTS] += ach_set_put(hostset, 256, ach_hash(u, l)); }
  }
  if (vault.n >= 50) { ach_v[AST_SEEN] = vault.n - never; ach_seen_goal = vault.n; }
}
static double ach_have(int k) { return ach_v[ACH[k].stat]; }
static double ach_goal(int k) { return ACH[k].stat == AST_SEEN ? ach_seen_goal : ACH[k].goal; }
static int ach_done(int k) { return ach_have(k) >= ach_goal(k); }
static int cel_k = -1; static unsigned cel_at; static float cel_t;
// Each unlock's own little tune, to go with its animation: the sound, where it starts (semitones), its
// notes, how far apart (ms) and how soft
static void cel_jingle(int fx) {
  static const struct { signed char id, base, n, notes[5]; short gap; unsigned char soft; } J[] = {
    [FX_HEARTBEAT] = {SFX_SELECT, -5, 4, {0, 0, 7, 12}, 150, 60},  // (two beats, then up)
    [FX_CONFETTI] = {SFX_SELECT, 0, 5, {0, 4, 7, 12, 16}, 55, 0},  // (a quick bright run)
    [FX_RIPPLES] = {SFX_TICK, -2, 4, {12, 7, 4, 0}, 120, 80},      // (drops, falling away)
    [FX_FAN] = {SFX_TICK, 0, 5, {0, 2, 4, 5, 7}, 45, 30},          // (cards flicked out)
    [FX_STACK] = {SFX_TICK, -5, 4, {0, 5, 10, 15}, 110, 60},       // (tiles landing, each higher)
    [FX_ORBIT] = {SFX_SELECT, 0, 5, {0, 7, 12, 7, 12}, 90, 40},    // (round and round)
    [FX_FIREWORKS] = {SFX_DONE, 0, 3, {0, 7, 12}, 140, 0},         // (bursts)
    [FX_BLINK] = {SFX_SELECT, -3, 3, {0, 12, 7}, 160, 90},          // (an eye opening)
    [FX_HEARTS] = {SFX_SELECT, 2, 4, {0, 4, 9, 12}, 80, 30},       // (sweet)
    [FX_SAND] = {SFX_TICK, 0, 5, {12, 9, 7, 4, 0}, 85, 120},        // (trickling down)
    [FX_TAGS] = {SFX_TICK, 2, 4, {0, 3, 7, 10}, 60, 20},           // (tags flying in)
    [FX_SWEEP] = {SFX_SELECT, 0, 4, {0, 5, 9, 14}, 65, 0},         // (a swish of light)
    [FX_NIGHT] = {SFX_SELECT, -7, 3, {0, 3, 10}, 200, 170},         // (low, soft, slow)
    [FX_STARS] = {SFX_SELECT, 5, 4, {0, 7, 4, 11}, 110, 50},       // (twinkles)
    [FX_PAGES] = {SFX_TICK, 3, 5, {0, 2, 0, 2, 7}, 50, 60},         // (pages riffling)
    [FX_RADAR] = {SFX_TICK, 7, 3, {0, 0, 0}, 260, 30},              // (pings)
    [FX_FILM] = {SFX_TICK, 0, 5, {0, 0, 0, 0, 12}, 70, 40},         // (a projector's clatter)
  };
  if (fx < 0 || fx >= (int)(sizeof J / sizeof J[0])) { sfx(SFX_DONE); return; }
  sfx(SFX_DONE); // (the reward itself, then its tune over it)
  sfx_arp(J[fx].id, J[fx].base, J[fx].notes, J[fx].n, J[fx].gap, J[fx].soft, 220);
}
static LvVideo *wv_vid; // (web.c: the Browser's)
static void cel_watch(void) {
  static int seen_n = -1; // (the vault's count as it was opened: what it already had isn't celebrated)
  static int c_n = -1, c_nv = -1, c_vg = -1, c_owl = -1; static unsigned c_at;
  if (!(cfg.cel & CEL_SEEDED)) {
    ach_compute();
    for (int k = 0; k < NACH; k++) if (ACH[k].stat == AST_STREAK && ach_done(k)) cfg.cel |= 1 << k;
    cfg.cel |= CEL_SEEDED; cfg_save();
  }
  // (opened in the small hours: a night owl)
  if (!cfg.owl && loaded_vault && frame_no % 600 == 1) { struct tm l; lv_local_tm(time(NULL), &l); if (l.tm_hour < 5) { cfg.owl = 1; cfg_save(); } }
  if (!loaded_vault) seen_n = -1;
  else if (seen_n < 0) {
    seen_n = vault.n;
    ach_compute(); c_n = vault.n; c_nv = vault.nviews; c_vg = vgen; c_owl = cfg.owl; c_at = frame_no;
    int had = cfg.cel;
    for (int k = 0; k < NACH; k++) if (ACH[k].stat != AST_STREAK && ACH[k].stat != AST_OWL && ach_done(k)) cfg.cel |= 1 << k;
    if (cfg.cel != had) cfg_save();
  }
  if (cel_k >= 0) { // (up: a tap or ✕/○ puts it away; five seconds, and it goes by itself)
    int up = frame_no - cel_at < 300 && screen != S_COVER && screen != S_CALC;
    if (up && frame_no - cel_at > 14 && (in.tap || (in.pressed & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE)))) { up = 0; sfx(SFX_CLOSE); }
    if (up || cel_t > 0.05f) { in.tap = 0; in.pressed &= ~(SCE_CTRL_CROSS | SCE_CTRL_CIRCLE); }
    if (!up && frame_no - cel_at < 300) cel_at = frame_no - 300;
    cel_t += ((up ? 1.0f : 0.0f) - cel_t) * fminf(1, 0.18f * ft);
    if (!up && cel_t < 0.01f) { cel_k = -1; cel_t = 0; }
    return;
  }
  // (a new one comes when the screen is free for it: not over the PIN, a video, a comic, the cover)
  if (!cfg.onboarded || undo.tr || batt_at || frame_no < 120) return;
  if (screen == S_COVER || screen == S_CALC || screen == S_PIN || screen == S_UNLOCKING || screen == S_LOCKED || screen == S_PICK ||
      screen == S_VIEWER || (screen == S_WEBVIEW && wv_vid) || screen == S_READER || screen == S_SHOW || screen == S_TEST) return;
  if (loaded_vault && (c_n != vault.n || c_nv != vault.nviews || c_vg != vgen || c_owl != cfg.owl) && frame_no - c_at > 90) {
    ach_compute(); c_n = vault.n; c_nv = vault.nviews; c_vg = vgen; c_owl = cfg.owl; c_at = frame_no;
  } else if (!loaded_vault) { ach_v[AST_STREAK] = cfg.streak_best; ach_v[AST_OWL] = cfg.owl; }
  for (int k = 0; k < NACH; k++) {
    if (cfg.cel & (1 << k)) continue;
    if (ACH[k].stat != AST_STREAK && ACH[k].stat != AST_OWL && !loaded_vault) continue;
    if (!ach_done(k)) continue;
    cfg.cel |= 1 << k; cfg_save();
    cel_k = k; cel_at = frame_no; cel_t = 0;
    cel_jingle(ACH[k].fx);
    break;
  }
}
// (an icon squeezed across and up and down on its own: a badge turning, blinking)
static void icon_xy(const char *name, float cx, float cy, float sx, float sy, unsigned col) {
  vita2d_texture *t = ui_icon(name);
  if (!t || sx <= 0.01f || sy <= 0.01f) return;
  if (fabsf(sx - 1) < 0.015f && fabsf(sy - 1) < 0.015f) { float w = vita2d_texture_get_width(t), h = vita2d_texture_get_height(t); vita2d_draw_texture_tint(t, (int)(cx - w / 2), (int)(cy - h / 2), col); return; }
  float w = vita2d_texture_get_width(t) * sx, h = vita2d_texture_get_height(t) * sy;
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  vita2d_draw_texture_tint_scale(t, cx - w / 2, cy - h / 2, sx, sy, col);
}
static float cel_rnd(int k, int salt) { unsigned h = (unsigned)(k * 2654435761u) ^ (unsigned)(salt * 40503u); h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (h & 65535) / 65535.0f; }
static float back_out(float p) { const float s = 1.70158f * 1.3f; return 1 + (s + 1) * powf(p - 1, 3) + s * powf(p - 1, 2); }
static float bounce_out(float p) { // (a ball dropped: lands, bounces twice, settles)
  if (p < 1 / 2.75f) return 7.5625f * p * p;
  if (p < 2 / 2.75f) { p -= 1.5f / 2.75f; return 7.5625f * p * p + 0.75f; }
  if (p < 2.5f / 2.75f) { p -= 2.25f / 2.75f; return 7.5625f * p * p + 0.9375f; }
  p -= 2.625f / 2.75f; return 7.5625f * p * p + 0.984375f;
}
// The effect behind the badge (back: 1) or in front of it (0): each achievement its own, from the time alone
static void cel_fx(int fx, int back, float cx, float cy, float age, int a, float bx, float by, float bw, float bh) {
  unsigned C3[3] = {ACC, ACC2, TEXT};
  switch (fx) {
    case FX_HEARTBEAT: // (little hearts rising and swaying out of it, as it beats)
      if (back || age > 150) break;
      for (int k = 0; k < 12; k++) {
        float t = age - k * 6; if (t < 0 || t > 80) continue;
        float u = t / 80, x = cx + (cel_rnd(k, 1) - 0.5f) * 90 + sinf(t * 0.12f + k) * 10, y = cy - 10 - u * 120;
        heart(x, y, 5 + 4 * cel_rnd(k, 2), with_alpha(k % 3 ? ACC : ACC2, (int)(a * (1 - u) * fminf(1, t / 8))));
      }
      break;
    case FX_CONFETTI: // (thrown up out of the badge, falling and turning)
      if (back || age > 110) break;
      for (int k = 0; k < 30; k++) {
        float ang = -3.14159f * (0.08f + 0.84f * cel_rnd(k, 3)), sp = 3.2f + 3.6f * cel_rnd(k, 4), t = age;
        float x = cx + cosf(ang) * sp * t * 1.3f, y = cy + sinf(ang) * sp * t + 0.055f * t * t;
        float fade = fminf(1, (110 - age) / 40.0f), w = 3 + (k % 3), h = 7 - (k % 3) * 1.5f, tw = fabsf(sinf(t * 0.25f + k));
        rrect_round(x - w / 2, y - h * tw / 2, w, fmaxf(1.5f, h * tw), 1, with_alpha(C3[k % 3], (int)(a * fade)));
      }
      break;
    case FX_RIPPLES: // (rings running out from where it landed, one after another)
      if (!back) break;
      for (int k = 0; k < 4; k++) {
        float t = age - 22 - k * 9; if (t < 0 || t > 60) continue;
        float u = t / 60, r = 40 + u * 150;
        for (int w = 0; w < 2; w++) { float rr = r + w * 1.5f;
          for (int s = 0; s < 48; s++) { float an = s * 6.2832f / 48; circle(cx + cosf(an) * rr, cy + sinf(an) * rr * 0.55f, 1.6f, with_alpha(ACC, (int)(a * (1 - u) * 0.7f))); } }
      }
      break;
    case FX_FAN: // (cards fanning out behind it like a hand of them, then folding away)
      if (!back || age > 150) break;
      { float o = fminf(1, age / 22.0f), c = age > 110 ? (age - 110) / 40.0f : 0; o = back_out(o) * (1 - c);
        for (int k = -3; k <= 3; k++) { if (!k) continue;
          float an = k * 0.32f * o - 1.5708f, r = 62;
          float x = cx + cosf(an) * r, y = cy + 14 + sinf(an) * r * 0.9f;
          rrect_round(x - 14, y - 19, 28, 38, 6, with_alpha(mix_col(SURF2, ACC, 0.3f + 0.1f * abs(k)), (int)(a * (1 - c))));
          rrect_round(x - 11, y - 16, 22, 15, 4, with_alpha(TEXT, (int)(a * 0.18f * (1 - c)))); } }
      break;
    case FX_STACK: // (tiles dropping in either side, piling up)
      if (!back || age > 160) break;
      for (int k = 0; k < 10; k++) {
        float t = age - k * 5; if (t < 0) continue;
        int side = k & 1, lvl = k / 2;
        float land = cy + 38 - lvl * 13, p = fminf(1, t / 16.0f), y = land - (1 - bounce_out(p)) * 160;
        float x = cx + (side ? 78 : -78) + (cel_rnd(k, 5) - 0.5f) * 6;
        float fade = age > 120 ? 1 - (age - 120) / 40.0f : 1;
        rrect_round(x - 20, y - 6, 40, 11, 4, with_alpha(k % 3 ? ACC : mix_col(ACC, TEXT, 0.4f), (int)(a * fade)));
      }
      break;
    case FX_ORBIT: // (seven days: dots circling it, lit one by one)
      if (age > 200) break;
      for (int k = 0; k < 7; k++) {
        float an = k * 6.2832f / 7 + age * 0.05f, r = 56 + 6 * sinf(age * 0.08f);
        float lit = fminf(1, fmaxf(0, (age - 10 - k * 6) / 8.0f));
        int front = sinf(an) > 0;
        if (front == back) continue;
        float x = cx + cosf(an) * r, y = cy + sinf(an) * r * 0.42f;
        float fade = age > 160 ? 1 - (age - 160) / 40.0f : 1;
        circle(x, y, 5 + 3 * lit, with_alpha(lit > 0.5f ? ACC : SURF2, (int)(a * fade)));
        if (lit > 0.9f) circle(x, y, 10, with_alpha(ACC, (int)(a * 0.25f * fade)));
      }
      break;
    case FX_FIREWORKS: // (one burst after another over the card, each a ring of sparks falling)
      if (back || age > 200) break;
      for (int b = 0; b < 5; b++) {
        float t = age - b * 22; if (t < 0 || t > 70) continue;
        float ox = bx + 50 + cel_rnd(b, 7) * (bw - 100), oy = by - 20 + cel_rnd(b, 8) * 80;
        unsigned c = C3[b % 3];
        if (t < 12) { circle(ox, oy + (12 - t) * 8, 2.5f, with_alpha(c, a)); continue; } // (the rocket going up)
        float u = (t - 12) / 58;
        for (int k = 0; k < 16; k++) {
          float an = k * 6.2832f / 16, sp = 70 * (1 - (1 - u) * (1 - u));
          circle(ox + cosf(an) * sp, oy + sinf(an) * sp + 30 * u * u, 2.6f * (1 - u) + 0.6f, with_alpha(c, (int)(a * (1 - u))));
        }
      }
      break;
    case FX_BLINK: // (rays of light turning slowly behind it)
      if (!back || age > 220) break;
      { float o = fminf(1, age / 30.0f) * (age > 180 ? 1 - (age - 180) / 40.0f : 1);
        for (int k = 0; k < 12; k++) {
          float an = k * 6.2832f / 12 + age * 0.012f;
          for (int s = 0; s < 9; s++) { float r = 46 + s * 11; circle(cx + cosf(an) * r, cy + sinf(an) * r, 4 - s * 0.35f, with_alpha(ACC, (int)(a * o * 0.35f * (1 - s / 9.0f)))); }
        } }
      break;
    case FX_HEARTS: // (a burst of hearts out to every side, falling)
      if (back || age > 130) break;
      for (int k = 0; k < 18; k++) {
        float an = k * 6.2832f / 18 + cel_rnd(k, 9) * 0.3f, sp = 2.6f + 2.2f * cel_rnd(k, 10), t = age;
        float x = cx + cosf(an) * sp * t, y = cy + sinf(an) * sp * t * 0.8f + 0.03f * t * t;
        heart(x, y, 4 + 4 * cel_rnd(k, 11) + 2 * sinf(t * 0.3f), with_alpha(k & 1 ? ACC : ACC2, (int)(a * fminf(1, (130 - age) / 40.0f))));
      }
      break;
    case FX_SAND: // (sand falling through it, gathering in a little heap under)
      if (back || age > 200) break;
      { float fade = age > 160 ? 1 - (age - 160) / 40.0f : 1;
        for (int k = 0; k < 24; k++) {
          float t = fmodf(age * 1.4f + k * 7, 60); if (age < 20) continue;
          float x = cx + (cel_rnd(k, 12) - 0.5f) * 6, y = cy + 40 + t * 1.2f;
          circle(x, y, 1.6f, with_alpha(ACC2, (int)(a * fade * (1 - t / 60))));
        }
        float hp = fminf(1, fmaxf(0, (age - 20) / 120.0f));
        for (int s = 0; s < 14; s++) { float u = (s - 6.5f) / 6.5f; circle(cx + u * 30 * hp, cy + 116 - (1 - u * u) * 10 * hp, 3, with_alpha(ACC2, (int)(a * fade * hp))); } }
      break;
    case FX_TAGS: // (tags flying in from the card's edges into the badge)
      if (back || age > 90) break;
      for (int k = 0; k < 10; k++) {
        float t = age - k * 4, p = fminf(1, fmaxf(0, t / 30.0f)); if (t < 0 || p >= 1) continue;
        float sx = k & 1 ? bx + bw + 20 : bx - 20, sy = by + cel_rnd(k, 13) * bh;
        float e = p * p, x = sx + (cx - sx) * e, y = sy + (cy - sy) * e - sinf(p * 3.14159f) * 40;
        rrect_round(x - 16, y - 7, 32, 14, 7, with_alpha(k % 3 ? mix_col(SURF2, ACC, 0.5f) : ACC, (int)(a * (1 - e * 0.5f))));
        circle(x - 10, y, 2, with_alpha(TEXT, (int)(a * 0.7f)));
      }
      break;
    case FX_SWEEP: // (a band of light sweeping over the card, sparkles left twinkling)
      if (back) break;
      { float t = age - 16; if (t > 0 && t < 40) { float x = bx - 80 + (bw + 160) * t / 40;
          for (int s = 0; s < 10; s++) vita2d_draw_rectangle(x + s * 4 - s * 0.0f, by + 2, 4, bh - 4, with_alpha(TEXT, (int)(a * 0.09f * (1 - fabsf(s - 4.5f) / 5)))); }
        for (int k = 0; k < 14; k++) {
          float t2 = age - 20 - k * 4; if (t2 < 0 || t2 > 60) continue;
          float s = sinf(t2 / 60 * 3.14159f), x = bx + 20 + cel_rnd(k, 14) * (bw - 40), y = by + 10 + cel_rnd(k, 15) * (bh - 20);
          rrect(x - 0.75f, y - 6 * s, 1.5f, 12 * s, 0.75f, with_alpha(TEXT, (int)(a * s)));
          rrect(x - 6 * s, y - 0.75f, 12 * s, 1.5f, 0.75f, with_alpha(TEXT, (int)(a * s)));
        } }
      break;
    case FX_NIGHT: // (the card goes to night: a deep blue, stars coming out, one shooting across)
      if (!back) break;
      { float o = fminf(1, age / 40.0f);
        rrect_round(bx + 2, by + 1, bw - 4, bh - 2, 27, RGBA(18, 20, 52, (int)(a * 0.7f * o)));
        for (int k = 0; k < 26; k++) {
          float t = age - k * 3; if (t < 0) continue;
          float tw = 0.55f + 0.45f * sinf(age * 0.09f + k * 1.7f);
          circle(bx + 14 + cel_rnd(k, 16) * (bw - 28), by + 10 + cel_rnd(k, 17) * (bh * 0.6f), 1 + cel_rnd(k, 18) * 1.4f, with_alpha(TEXT, (int)(a * fminf(1, t / 10) * tw)));
        }
        float st = age - 60; if (st > 0 && st < 24) { float u = st / 24; for (int s = 0; s < 8; s++) circle(bx + bw * (0.85f - u * 0.6f) + s * 5, by + 20 + u * 40 - s * 3, 1.6f - s * 0.15f, with_alpha(TEXT, (int)(a * (1 - s / 8.0f) * (1 - u)))); } }
      break;
    case FX_STARS: // (a constellation drawing itself: points appearing, lines joining them)
      if (!back) break;
      { float px[8], py[8];
        for (int k = 0; k < 8; k++) { float an = k * 6.2832f / 8 + cel_rnd(k, 19) * 0.5f, r = 75 + cel_rnd(k, 20) * 50; px[k] = cx + cosf(an) * r * 1.6f; py[k] = cy + 40 + sinf(an) * r * 0.6f; }
        float fade = age > 200 ? fmaxf(0, 1 - (age - 200) / 40.0f) : 1;
        for (int k = 0; k < 8; k++) {
          float t = age - k * 7; if (t < 0) continue;
          if (k) { float p = fminf(1, t / 10); int n = (int)(14 * p); for (int s = 0; s <= n; s++) { float u = s / 14.0f; circle(px[k - 1] + (px[k] - px[k - 1]) * u, py[k - 1] + (py[k] - py[k - 1]) * u, 1, with_alpha(ACC, (int)(a * 0.6f * fade))); } }
          float pop = back_out(fminf(1, t / 12));
          circle(px[k], py[k], 3.5f * pop, with_alpha(TEXT, (int)(a * fade)));
          circle(px[k], py[k], 7 * pop, with_alpha(ACC, (int)(a * 0.3f * fade)));
        } }
      break;
    case FX_PAGES: // (pages turning over one after another behind it, like a book riffled)
      if (!back || age > 150) break;
      for (int k = 0; k < 6; k++) {
        float t = age - 10 - k * 8; if (t < 0 || t > 30) continue;
        float u = t / 30, sx = cosf(u * 3.14159f), pw = 46 * fabsf(sx);
        float x = sx > 0 ? cx : cx - pw;
        rrect(x, cy - 34, pw, 68, 4, with_alpha(sx > 0 ? mix_col(SURF2, TEXT, 0.5f) : mix_col(SURF2, ACC, 0.4f), (int)(a * 0.85f)));
        for (int l = 0; l < 5 && pw > 14; l++) vita2d_draw_rectangle(x + 6, cy - 24 + l * 11, pw - 12, 2, with_alpha(RGBA(20, 12, 16, 255), (int)(a * 0.3f)));
      }
      break;
    case FX_RADAR: // (a sweep going round, pings lighting up where it passes)
      if (!back || age > 210) break;
      { float o = fminf(1, age / 20.0f) * (age > 170 ? 1 - (age - 170) / 40.0f : 1), sw = age * 0.09f;
        for (int r = 1; r <= 3; r++) for (int s = 0; s < 60; s++) { float an = s * 6.2832f / 60; circle(cx + cosf(an) * r * 34, cy + sinf(an) * r * 34, 1, with_alpha(ACC, (int)(a * o * 0.35f))); }
        for (int s = 0; s < 14; s++) { float an = sw - s * 0.06f; for (int q = 2; q < 20; q++) circle(cx + cosf(an) * q * 5.4f, cy + sinf(an) * q * 5.4f, 1.6f, with_alpha(ACC, (int)(a * o * 0.5f * (1 - s / 14.0f)))); }
        for (int k = 0; k < 5; k++) { float an = cel_rnd(k, 21) * 6.2832f, r = 50 + cel_rnd(k, 22) * 50;
          float since = fmodf(sw - an + 62.832f, 6.2832f); float g = since < 2.5f ? 1 - since / 2.5f : 0;
          circle(cx + cosf(an) * r, cy + sinf(an) * r, 3 + 4 * g, with_alpha(TEXT, (int)(a * o * (0.3f + 0.7f * g)))); } }
      break;
    case FX_FILM: // (a film strip running across behind it)
      if (!back || age > 220) break;
      { float o = fminf(1, age / 16.0f) * (age > 180 ? 1 - (age - 180) / 40.0f : 1), off = fmodf(age * 3.2f, 60);
        vita2d_draw_rectangle(bx + 2, cy - 30, bw - 4, 60, RGBA(14, 10, 16, (int)(a * o * 0.9f)));
        for (float x = bx + 2 - off; x < bx + bw - 2; x += 60) {
          if (x > bx) rrect(x + 6, cy - 21, 48, 42, 5, with_alpha(mix_col(SURF2, ACC, 0.35f), (int)(a * o)));
          for (int h = 0; h < 4; h++) { float hx = x + h * 15 + 4; if (hx < bx + 4 || hx > bx + bw - 12) continue; rrect(hx, cy - 28, 8, 5, 1.5f, with_alpha(TEXT, (int)(a * o * 0.6f))); rrect(hx, cy + 23, 8, 5, 1.5f, with_alpha(TEXT, (int)(a * o * 0.6f))); }
        } }
      break;
  }
}
static void cel_draw(void) {
  if (cel_k < 0 || cel_t <= 0.01f) return;
  float u = cel_t, e = 1 - (1 - u) * (1 - u);
  int a = (int)(255 * e), fx = ACH[cel_k].fx;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, a * 2 / 5));
  float bw = 430, bh = 236, bx = W / 2 - bw / 2, by = H / 2 - bh / 2 + 10 + (1 - e) * 30;
  // (the glass card)
  rrect_round(bx, by + 6, bw, bh, 28, RGBA(0, 0, 0, a / 3));
  rrect_round(bx, by, bw, bh, 28, with_alpha(mix_col(SURF2, RGBA(0, 0, 0, 255), 0.35f), a * 240 / 255));
  rrect_round(bx + 1, by, bw - 2, bh, 28, with_alpha(TEXT, a / 9));
  rrect_round(bx + 2, by + 1, bw - 4, bh - 2, 27, with_alpha(mix_col(SURF2, ACC, 0.2f), a * 240 / 255));
  rrect_round(bx + 12, by + 3, bw - 24, 46, 22, with_alpha(TEXT, a / 18));
  // (its badge comes in its own way: each achievement moves differently)
  float age = (float)(frame_no - cel_at), cx = W / 2, cy = by + 2;
  float p = fminf(1, age / 18.0f), sx = 1, sy = 1, dx = 0, dy = 0, rot_glow = 0;
  switch (fx) {
    case FX_HEARTBEAT: { float s = back_out(p); float beat = age > 20 ? 0.09f * fmaxf(0, sinf((age - 20) * 0.35f)) * expf(-(age - 20) / 60) : 0; sx = sy = s + beat; break; }
    case FX_RIPPLES: case FX_STACK: { float q = fminf(1, age / 26.0f); dy = -(1 - bounce_out(q)) * 150; sx = sy = 1; if (q < 1 && q > 0.33f) { float sq = fmaxf(0, 0.12f * sinf(q * 30)); sx = 1 + sq; sy = 1 - sq; } break; }
    case FX_SAND: case FX_RADAR: { float q = fminf(1, age / 30.0f), turn = (1 - (1 - q) * (1 - q) * (1 - q)) * 6.2832f * 2; sx = fabsf(cosf(turn)); sy = 1; if (sx < 0.06f) sx = 0.06f; break; }
    case FX_BLINK: { float s = back_out(p); sx = s; sy = s; float bt = age - 30; if (bt > 0 && bt < 12) sy *= 0.12f + 0.88f * fabsf(cosf(bt / 12 * 3.14159f)); bt = age - 46; if (bt > 0 && bt < 10) sy *= 0.12f + 0.88f * fabsf(cosf(bt / 10 * 3.14159f)); break; }
    case FX_NIGHT: { float q = fminf(1, age / 40.0f); sx = sy = 0.6f + 0.4f * (1 - (1 - q) * (1 - q)); dy = (1 - q) * 30; rot_glow = 1; break; }
    case FX_FILM: { float q = fminf(1, age / 24.0f); dx = -(1 - back_out(q)) * 260; break; }
    case FX_TAGS: { float q = fminf(1, fmaxf(0, (age - 26) / 18.0f)); sx = sy = 0.3f + 0.7f * back_out(q) + (age > 26 && age < 60 ? 0.05f * sinf((age - 26) * 0.6f) * expf(-(age - 26) / 12) : 0); break; }
    case FX_PAGES: { float q = fminf(1, age / 24.0f); sy = back_out(q); sx = 1 - 0.25f * (1 - q); break; }
    case FX_ORBIT: case FX_STARS: { float q = fminf(1, age / 30.0f); float s = back_out(q); sx = sy = s; dy = (1 - q) * 40 - sinf(q * 3.14159f) * 14; break; }
    case FX_FIREWORKS: { float q = fminf(1, age / 14.0f); dy = (1 - q) * (1 - q) * 120; sx = sy = 1; if (q >= 1 && age < 30) { float k = (age - 14) / 16; sx = sy = 1 + 0.25f * sinf(k * 3.14159f); } break; }
    default: sx = sy = back_out(p);
  }
  sx = fmaxf(0.05f, sx); sy = fmaxf(0.05f, sy);
  cel_fx(fx, 1, cx, cy, age, a, bx, by, bw, bh);
  float gl = 0.5f + 0.5f * sinf(frame_no * 0.07f), r = 38, bcx = cx + dx, bcy = cy + dy;
  float rx = r * sx, ry2 = r * sy;
  if (fabsf(sx - sy) < 0.01f) {
    circle(bcx, bcy, rx + 8 + gl * 4 + rot_glow * 6, with_alpha(rot_glow ? RGBA(150, 160, 255, 255) : ACC, a / 5));
    circle(bcx, bcy + 3, rx, RGBA(0, 0, 0, a / 3));
    circle(bcx, bcy, rx, with_alpha(ACC, a));
    circle(bcx, bcy - rx * 0.3f, rx * 0.6f, RGBA(255, 255, 255, a / 5));
  } else { // (squeezed: an ellipse of rounded rectangles, the coin turning, the eye blinking)
    float m = fminf(rx, ry2);
    rrect_round(bcx - rx - 6, bcy - ry2 - 6, rx * 2 + 12, ry2 * 2 + 12, m + 6, with_alpha(ACC, a / 6));
    rrect_round(bcx - rx, bcy - ry2 + 3, rx * 2, ry2 * 2, m, RGBA(0, 0, 0, a / 3));
    rrect_round(bcx - rx, bcy - ry2, rx * 2, ry2 * 2, m, with_alpha(ACC, a));
    rrect_round(bcx - rx * 0.6f, bcy - ry2 * 0.9f, rx * 1.2f, ry2 * 0.9f, fminf(rx * 0.6f, ry2 * 0.45f), RGBA(255, 255, 255, a / 5));
  }
  icon_xy(ACH[cel_k].ic, bcx, bcy, sx, sy, RGBA(20, 12, 16, a));
  cel_fx(fx, 0, cx, cy, age, a, bx, by, bw, bh);
  int ka = a;
  int kw = text_w(13, ACH[cel_k].kick) + 30;
  rrect_round(cx - kw / 2, by + 52, kw, 26, 13, with_alpha(mix_col(SURF2, ACC, 0.3f), ka * 220 / 255));
  text_center((int)cx, (int)(by + 70), with_alpha(ACC, ka), 13, ACH[cel_k].kick);
  text_center((int)cx, (int)(by + 116), with_alpha(TEXT, a), 26, ACH[cel_k].name);
  text_center((int)cx, (int)(by + 148), with_alpha(mix_col(TEXT, SURF2, 0.35f), a), 16, ACH[cel_k].sub);
  text_center((int)cx, (int)(by + 200), with_alpha(FAINT, a), 13, ACH[cel_k].page ? "In Your stats  \xc2\xb7  tap to carry on" : "Tap to carry on");
  // (the time it stays: a thin accent line running down)
  float left = 1 - fminf(1, age / 300.0f);
  rrect_round(bx + 40, by + bh - 16, (bw - 80) * left, 3, 1.5f, with_alpha(ACC, a * 3 / 4));
}

static unsigned char *picked; static int npicked, selecting; // (library_tools.c's: tentative definitions)
static void wf_stop(void); // (screens/wifi.c)
static void close_vault(void) {
  if (!loaded_vault) return;
  wf_stop(); // (nothing still coming in over Wi-Fi)
  undo_commit(); // (a delete still held for its Undo: made now, before the vault's strings go)
  pthread_mutex_lock(&mx);
  vgen++; // (the thumbnail thread's work for this vault is dropped from now on)
  nwant = 0;
  big_ask.item = -1;
  pthread_mutex_unlock(&mx);
  tint_save(cache_dir, vault.has_key);
  saver_flush();
  snap_settle();
  pthread_mutex_lock(&vmx);
  lv_vault_save_views(&vault);
  drop_textures();
  loaded_vault = 0;
  lv_vault_free(&vault);
  pthread_mutex_unlock(&vmx);
  tint_free();
  free(picked); picked = NULL; npicked = 0; selecting = 0; // (sized for this vault: the next may be bigger)
}
static int decoy_session; // (opened with the decoy PIN: nothing about the lock, or which vault, changes)
static int is_drive_vault(const char *root); // (livearea.c)
static void open_start_vault(void);
static void la_update_stats(void);
static void open_vault(const char *path_in) {
  char path[512];
  snprintf(path, sizeof path, "%s", path_in);
  close_vault();
  pthread_mutex_lock(&vmx);
  lv_vault_init(&vault, path);
  pthread_mutex_unlock(&vmx);
  if (!decoy_session) {
    snprintf(cfg.vault, sizeof cfg.vault, "%s", path);
    if (!is_drive_vault(path)) snprintf(cfg.local_vault, sizeof cfg.local_vault, "%s", path);
    cfg_save();
  }
  screen = vault.untraceable ? S_LOCKED : S_UNLOCKING;
}
// Unlocking (two seconds of key making) and reading the vault (a big one takes a while) happen on a
// thread of their own, so the screen keeps moving: the main loop looks at load_state.
static volatile int load_state; // 0 idle, 1 working, 2 done, 3 failed, 4 wrong password, 5 no check file
static const char *load_why;
static char password[128];
static void *load_main(void *arg) {
  pin_to_core(1); // (off the drawing thread's core)
  int unlock = (int)(intptr_t)arg;
  pthread_mutex_lock(&vmx);
  int st = 2;
  if (unlock) {
    int ok = lv_vault_unlock(&vault, password);
    memset(password, 0, sizeof password);
    if (ok != 1) st = ok == 0 ? 4 : 5;
  }
  if (st == 2 && lv_vault_load(&vault, &load_why) != 0) st = 3;
  pthread_mutex_unlock(&vmx);
  load_state = st;
  return NULL;
}
static void start_load(int unlock) {
  load_state = 1;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  if (pthread_create(&t, &at, load_main, (void *)(intptr_t)unlock) != 0) { load_main((void *)(intptr_t)unlock); return; }
  pthread_detach(t);
}
static void web_start(void); // (web.c: its threads, started under the loading screen)
static void show_opened(void); // (slideshow.c: Continue watching read, the session's stages made again)
