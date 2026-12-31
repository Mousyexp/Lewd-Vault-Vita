// The phone's PIN lock and its stats page, on the Vita. Compiled inside main.c.
//
// PIN lock: a PIN pad when the app starts and (by choice) when the Vita wakes. A decoy PIN opens
// another vault instead (a harmless one, chosen in Settings), and nothing on the screen tells the two
// apart. Wrong tries are counted and told after the next right one; after five, it waits 30 s between
// tries. The PINs are kept as salted, many-times-hashed SHA-256 in ux0:data/LWDV00001/pin.txt. It's a
// lock on the app, not encryption: an Untraceable vault is what keeps the files themselves safe.
//
// Stats: what the vault holds and how it's been looked at, from index.csv and views.csv.

static struct {
  int on, on_wake;
  char hash[65], salt[33], decoy_hash[65], decoy_vault[512];
  int wrong;          // (wrong tries since the last right one)
  long long wrong_at; // (the last one's time)
  int len, decoy_len;  // (how many digits each has: the pad's dots; 0 not known, from before it was kept)
} pin;
static char pin_typed[8];
static int pin_sel = 4;       // (the key the D-pad is on: 0-9 are the digits' keys, 10 back, 11 OK)
static int pin_return = -1;   // (the screen behind the lock; -1: the app starting)
static unsigned pin_wait_until;
// (the animations: when the lock went up, when each dot and key last changed, the last wrong try, the unlock's start)
static unsigned pin_out; // (when the loading screen began to turn into the PIN screen; 0: it came up some other way)
static unsigned pin_shown, pin_dot_at[6], pin_dot_gone_at[6], pin_key_at[12], pin_fail_at, pin_ok_at;
static int pin_ok_kind; // (0 none; 1 the PIN, 2 the decoy's: what happens once the unlock has played)
static float pin_kx[12], pin_ky[12]; // (where each key is drawn: a digit flies from it to its dot)
static signed char pin_dot_from[6];  // (the key each dot's digit came from)
static char pin_asked[8], pin_tried[8]; // (being tried: OK pressed, or as many digits as there can be; and the last ones tried by themselves)
static void pin_finish(void);

static void pin_hash(const char *p, const char *salt, char out[65]) {
  uint8_t d[32];
  char buf[128];
  snprintf(buf, sizeof buf, "lewd-vault/pin/%s/%s", salt, p);
  lv_sha256((const uint8_t *)buf, strlen(buf), d);
  for (int k = 0; k < 4999; k++) { uint8_t x[64]; memcpy(x, d, 32); memcpy(x + 32, salt, 32); lv_sha256(x, 64, d); }
  for (int k = 0; k < 32; k++) snprintf(out + 2 * k, 3, "%02x", d[k]);
}
// The sums have a thread of their own: they're slow on purpose, some 60 ms, and that was four frames gone as a dot
// lands or the pad opens. Begun with the last digit, they're there before they're asked for.
static struct { pthread_mutex_t m; int state, drop; char typed[16], salt[33], hash[65]; } pin_job = {.m = PTHREAD_MUTEX_INITIALIZER}; // (state: 1 being worked out, 2 there)
static void *pin_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  char h[65];
  const SceUID me = sceKernelGetThreadId();
  sceKernelChangeThreadPriority(me, LV_PRIO - 16); // (somebody's waiting at the door: before every page's own work, all of it going again after a sleep)
  pin_hash(pin_job.typed, pin_job.salt, h);
  pthread_mutex_lock(&pin_job.m);
  memcpy(pin_job.hash, h, sizeof h);
  pin_job.state = 2;
  if (pin_job.drop) { memset(pin_job.typed, 0, sizeof pin_job.typed); pin_job.state = pin_job.drop = 0; }
  pthread_mutex_unlock(&pin_job.m);
  sceKernelChangeThreadPriority(me, LV_PRIO); // (one of the helpers, which stay)
  return NULL;
}
// What these digits come to, in o; 0 while that's being worked out
static int pin_hash_of(const char *typed, char o[65]) {
  int there = 0, begin = 0;
  pthread_mutex_lock(&pin_job.m);
  if (pin_job.state == 2 && !strcmp(pin_job.typed, typed)) { memcpy(o, pin_job.hash, 65); there = 1; }
  else if (pin_job.state != 1) { snprintf(pin_job.typed, sizeof pin_job.typed, "%s", typed); memcpy(pin_job.salt, pin.salt, sizeof pin_job.salt); pin_job.state = 1; pin_job.drop = 0; begin = 1; }
  pthread_mutex_unlock(&pin_job.m);
  if (begin) {
    if (!aside(pin_main, NULL, 32)) { pin_main(NULL); return pin_hash_of(typed, o); }
  }
  return there;
}
static void pin_forget(void) { // (no digits left in memory)
  memset(pin_typed, 0, sizeof pin_typed); memset(pin_asked, 0, sizeof pin_asked); memset(pin_tried, 0, sizeof pin_tried);
  pthread_mutex_lock(&pin_job.m);
  if (pin_job.state == 1) pin_job.drop = 1;
  else { memset(pin_job.typed, 0, sizeof pin_job.typed); pin_job.state = 0; }
  pthread_mutex_unlock(&pin_job.m);
}
static void pin_save(void) { // (by the writer; no other digits are tried until it's on the card: pin_answer)
  MemF f = {0};
  mf_printf(&f, "%d\n%d\n%s\n%s\n%s\n%s\n%d\n%lld\n%d\n%d\n", pin.on, pin.on_wake, pin.hash, pin.salt, pin.decoy_hash, pin.decoy_vault, pin.wrong, pin.wrong_at, pin.len, pin.decoy_len);
  file_save(DATA "/pin.txt", &f);
  file_first(DATA "/pin.txt");
}
// (a whole line, whatever the room: a hash that fills its buffer mustn't leave its newline for the next)
static void pin_line(FILE *f, char *o, size_t cap) {
  char b[700];
  o[0] = 0;
  if (!fgets(b, sizeof b, f)) return;
  b[strcspn(b, "\r\n")] = 0;
  snprintf(o, cap, "%s", b);
}
static void pin_load(void) {
  FILE *f = app_open(DATA "/pin.txt", "r");
  if (!f) { lv_write_mend(DATA "/pin.txt"); f = app_open(DATA "/pin.txt", "r"); } // (a write of it cut short: the lock as it was)
  if (!f) return;
  char b[600];
  pin_line(f, b, sizeof b); pin.on = atoi(b);
  pin_line(f, b, sizeof b); pin.on_wake = atoi(b);
  pin_line(f, pin.hash, sizeof pin.hash);
  pin_line(f, pin.salt, sizeof pin.salt);
  pin_line(f, pin.decoy_hash, sizeof pin.decoy_hash);
  pin_line(f, pin.decoy_vault, sizeof pin.decoy_vault);
  pin_line(f, b, sizeof b); pin.wrong = atoi(b);
  pin_line(f, b, sizeof b); pin.wrong_at = atoll(b);
  pin_line(f, b, sizeof b); pin.len = atoi(b);
  pin_line(f, b, sizeof b); pin.decoy_len = atoi(b);
  if (pin.len < 4 || pin.len > 6) pin.len = 0;
  if (pin.decoy_len < 4 || pin.decoy_len > 6) pin.decoy_len = 0;
  fclose(f);
  if (strlen(pin.hash) != 64 || !pin.salt[0]) pin.on = 0;
}
static void pin_set(const char *p, int decoy) {
  if (!pin.salt[0]) {
    uint8_t r[16];
    lv_random(r, sizeof r);
    for (int k = 0; k < 16; k++) snprintf(pin.salt + 2 * k, 3, "%02x", r[k]);
  }
  pin_hash(p, pin.salt, decoy ? pin.decoy_hash : pin.hash);
  if (decoy) pin.decoy_len = (int)strlen(p); else pin.len = (int)strlen(p);
  // (turned on: it locks when the Vita wakes too, by default; a new PIN keeps the choice made)
  if (!decoy) { if (!pin.on) pin.on_wake = 1; pin.on = 1; }
  pin_save();
}
// The lock goes up: in front of the screen it's on (or before the vault opens, at start).
static void pin_lock(int from) {
  if (!pin.on) return;
  // (already up: it stays as it is, and where it goes back to stays too. Locked twice in one frame (a
  //  wake and the start's lock), the pad was put "behind" itself: the right PIN opened the pad again)
  if (screen == S_PIN) return;
  if (from == S_PIN) from = -1;
  pin_return = from;
  pin_forget();
  pin_shown = now_at(); pin_out = 0; pin_fail_at = pin_ok_at = 0; pin_ok_kind = 0;
  memset(pin_dot_at, 0, sizeof pin_dot_at); memset(pin_dot_gone_at, 0, sizeof pin_dot_gone_at); memset(pin_key_at, 0, sizeof pin_key_at);
  pin_sel = 4;
  // (five wrong already, the last under 30 s ago: the wait carries on, a restart doesn't skip it; a
  //  clock set back counts as just now)
  if (pin.wrong >= 5) {
    long long el = (long long)time(NULL) - pin.wrong_at;
    if (el < 30) { unsigned w = frame_no + (unsigned)((el < 0 ? 30 : 30 - el) * 60); if (w > pin_wait_until) pin_wait_until = w; }
  }
  screen = S_PIN;
}

static int pin_right(const char *h) { return !strcmp(h, pin.hash) ? 1 : pin.decoy_hash[0] && !strcmp(h, pin.decoy_hash) ? 2 : 0; }
static void pin_try(void) {
  if (frame_no < pin_wait_until || pin_ok_kind || pin_asked[0]) return;
  if (!pin_typed[0]) { sfx_nope(); return; } // (nothing typed is no try)
  snprintf(pin_asked, sizeof pin_asked, "%s", pin_typed);
}
// (each frame: whether what was tried is right, once that's known)
static void pin_answer(void) {
  char h[65];
  if (!pin_asked[0] || pin_ok_kind) return;
  // (the last wrong one's on the card first: the app closed then doesn't undo it. That file alone: back from a sleep the card
  //  takes its seconds, and with all else that waited to be written the right PIN stood there, complete, and nothing opened)
  if (!pin_hash_of(pin_asked, h) || !file_settled(DATA "/pin.txt")) { live(); return; }
  pin_asked[0] = 0;
  const int kind = pin_right(h);
  if (!kind) {
    for (int k = 0; k < (int)strlen(pin_typed) && k < 6; k++) pin_dot_gone_at[k] = now_at() + 10 + k * 2; // (they shake, then fall away one after another)
    pin_typed[0] = 0;
    sfx_pin_bad(); // (a low double buzz while the dots shake)
    pin_fail_at = now_at();
    pin.wrong++;
    pin.wrong_at = (long long)time(NULL);
    pin_save();
    if (pin.wrong >= 5) pin_wait_until = frame_no + 30 * 60;
    return;
  }
  sfx_pin_ok(); // (a little rising chord: the same for the decoy, so nothing tells them apart)
  // (right: the dots light up in turn and the page fades, then the vault: pin_finish)
  pin_ok_at = now_at();
  pin_ok_kind = kind;
}
static void pin_finish(void) {
  int decoy = pin_ok_kind == 2;
  pin_ok_kind = 0; pin_ok_at = 0;
  pin_forget(); // (the digits gone from memory once it's open)
  if (decoy) {
    // the decoy's vault, as if it were the one (wrong tries aren't told: whoever this is)
    decoy_session = 1;
    if (drive.state == DRV_SYNCING || drive.state == DRV_CODE) drive_cancel(); // (the real one's)
    if (pin.decoy_vault[0] && lv_is_vault(pin.decoy_vault)) { open_vault(pin.decoy_vault); return; }
    screen = S_PICK;
    find_vaults_soon(0);
    return;
  }
  if (decoy_session) {
    // (the real PIN after a decoy: back to the real vault)
    decoy_session = 0;
    if (cfg.vault[0] && lv_is_vault(cfg.vault)) { open_vault(cfg.vault); return; }
  }
  if (pin.wrong) {
    char m[120], when[32];
    struct tm l;
    lv_local_tm((time_t)pin.wrong_at, &l);
    strftime(when, sizeof when, "%d %b %H:%M", &l);
    snprintf(m, sizeof m, "%d wrong %s while you were away (the last at %s)", pin.wrong, pin.wrong == 1 ? "PIN" : "PINs", when);
    say(m);
    pin.wrong = 0;
    pin_save();
  }
  if (pin_return < 0 || pin_return == S_PIN) {
    // the app starting: now the vault (the one the LiveArea asked for, if it did)
    open_start_vault();
  } else screen = pin_return;
}

// The keys' pictures, made once at the size they're drawn (no scaling, so their edges stay smooth):
// the key (a disc), its rim (light from above: bright at the top, faint at the bottom) and its sheen
// (a soft glow across its top half). White, tinted as they're drawn.
#define PIN_KD 100 // (a key's diameter: big, for a thumb)
static vita2d_texture *pin_key_tex, *pin_rim_tex, *pin_sheen_tex;
static void pin_make_keys(void) {
  if (pin_key_tex) return;
  const int S = PIN_KD + 4;
  pin_key_tex = tex_new(S, S); pin_rim_tex = tex_new(S, S); pin_sheen_tex = tex_new(S, S);
  if (!pin_key_tex || !pin_rim_tex || !pin_sheen_tex) return;
  vita2d_texture *ts[3] = {pin_key_tex, pin_rim_tex, pin_sheen_tex};
  for (int t = 0; t < 3; t++) {
    uint8_t *d = vita2d_texture_get_datap(ts[t]);
    unsigned stride = vita2d_texture_get_stride(ts[t]);
    for (int y = 0; y < S; y++)
      for (int x = 0; x < S; x++) {
        float dx = x + 0.5f - S / 2.0f, dy = y + 0.5f - S / 2.0f, r = PIN_KD / 2.0f, dist = sqrtf(dx * dx + dy * dy);
        float inside = fminf(fmaxf(r - dist + 0.5f, 0), 1); // (one pixel of soft edge)
        float al = 0;
        if (t == 0) al = inside;
        else if (t == 1) { // (a 1.5 px ring, brighter at the top)
          float ring = fminf(fmaxf(1.5f - fabsf(dist - (r - 1.0f)) + 0.5f, 0), 1);
          al = ring * (0.35f + 0.65f * fminf(fmaxf(0.5f - dy / (2 * r), 0), 1));
        } else { // (a soft glow in the top half, falling away to nothing by the middle)
          float up = fminf(fmaxf(-dy / r, 0), 1);
          al = inside * up * up * 0.9f;
        }
        uint8_t *px = d + y * stride + x * 4;
        px[0] = px[1] = px[2] = 255;
        px[3] = (uint8_t)(al * 255);
      }
    vita2d_texture_set_filters(ts[t], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
}
static void pin_tex_at(vita2d_texture *t, float cx, float cy, float sc, unsigned col) {
  if (!t) return;
  float S = vita2d_texture_get_width(t);
  vita2d_draw_texture_tint_scale(t, cx - S * sc / 2, cy - S * sc / 2, sc, sc, col);
}
// Out of the loading screen, the PIN screen comes as that turned into it: the heart, full now, flies over to its place
// here, ever smaller, and is this screen's heart by the time it's there; the bar breaks into the dots; the keys glide in
// one after another, and the plum ground thins away. Its frames: when the heart sets off, and how long it takes; when it's
// there for the first time (and then a little past)
enum { PO_GO = 9, PO_LONG = 62, PO_THERE = PO_GO + 24, PO_END = 110 };
static void pin_from_loading(void) { pin_out = pin_shown; splash_until = 0; turn_stop(); turn_own = 1; } // (the loading screen's done with; no turn of the pages)
// (the icon on its way, over the ground: e, how far; back: how much of it is this screen's heart)
static float pin_out_heart(float cx, float hy, float *px, float *py, float *size) {
  const float f = (float)(frame_no - pin_out), e = cv_spring(cv_part(f, PO_GO, PO_GO + PO_LONG)), wind = cv_bump(cv_part(f, 0, PO_GO + 7)); // (a breath in before it goes)
  splash_f += (1 - splash_f) * ease(0.25f); // (full, on its way)
  *px = cv_mix(W / 2.0f, cx, e) + 10 * wind;
  *py = cv_mix(SP_OY + FL_H / 2.0f + 6, hy + 8, e) - 64 * sinf(3.1415927f * cv_01(e));
  *size = cv_mix(3.43f, 1, e) * (1 + 0.05f * wind);
  return cv_soft(cv_part(e, 0.45f, 0.86f));
}
static void draw_pin(void) {
  enum { OPEN = 26 }; // (the unlock, in frames: quick)
  static const char *const keys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "\u232b", "0", "OK"};
  const unsigned RED = RGBA(255, 86, 96, 255), INK = RGBA(20, 12, 16, 255);
  // Side by side, for the Vita's wide screen: the heart, the title and the dots at the left, the pad
  //  (big keys, for a thumb) at the right
  const float cx = 250, hy = 196, ty = hy + 96, dy0 = ty + 50, dgap = 38, padx = 660, colx = 118, rowy = 114, top = 106; // (both in the middle of the screen, or a hair below it)
  pin_make_keys();
  pin_answer();
  const float ok_t = pin_ok_at ? run(pin_ok_at, OPEN) : 0;
  if (pin_ok_at && ok_t >= 1) { pin_finish(); return; }
  // (behind it all, on the frame's own background: the picker's stripes, barely there, and soft hearts rising
  //  slowly, swaying as they go, fading in at the foot and out at the top)
  pk_stripes_over(pk_t(), with_alpha(ACC, 10));
  {
    SOFT(1);
    for (int k = 0; k < 9; k++) {
      const float span = H + 120, yy = fmodf(drift(0.22 + (k % 4) * 0.07, span) + k * 97.0f, span);
      heart(W * (0.06f + 0.11f * k) + wave(0.012f, k * 1.3f) * 26, H + 60 - yy, 9 + (k % 3) * 6, with_alpha(ACC, (int)(30 * sinf(yy / span * 3.14159f))));
    }
  }
  if (pin_out && (frame_no - pin_out >= PO_END || screen != S_PIN)) pin_out = 0;
  const unsigned out = pin_out;
  if (out) {
    const float u = run(out, 14);
    live();
    splash_ground(1 - cv_soft(run(out + 6, 40)));
    splash_words("Opening the vault\u2026", 18 * cv_in2(u), (int)(255 * (1 - u)));
  }
  const float in_t = out ? cv_glide(run(out + PO_THERE - 10, 44), 6) : cv_out3(run(pin_shown, 24)), gone = cv_in2(cv_part(ok_t, 0.5f, 1)); // (the page coming in; and going as it opens)
  const float bad = pin_fail_at ? 1 - run(pin_fail_at, 32) : 0, red = cv_01(bad * 2); // (a wrong one: 1 down to 0)
  const float shake = bad > 0 ? sinf((1 - bad) * 32 * 0.62f) * 15 * bad * bad : 0;
  const int n = (int)strlen(pin_typed), waits = frame_no < pin_wait_until;
  if (red > 0) { grad(0, 0, W, 90, RED, (int)(70 * red), 0, 0); grad(0, H - 90, W, 90, RED, 0, (int)(70 * red), 0); } // (a red glow from the edges)
  // the heart: breathing; a beat as a digit lands in its dot, and as each dot goes into it when the PIN's right
  {
    float hit_ = 0;
    for (int k = 0; k < 6; k++) if (pin_dot_at[k]) hit_ = fmaxf(hit_, 1 - run(pin_dot_at[k] + 9, 14));
    for (int k = 0; k < 6 && pin_ok_at; k++) hit_ = fmaxf(hit_, cv_bump(cv_part(ok_t * OPEN, 7 + k * 1.5f, 15 + k * 1.5f)));
    const float sc = 1 + 0.05f * wave(0.06f, 0) + 0.18f * cv_soft(hit_) + 0.9f * cv_in2(cv_part(ok_t, 0.35f, 1));
    float px = cx, py = hy + 8, size = 1, own = 1; // (out of the loading screen: where it is, how large, and how much of it is this one by now)
    if (out) {
      own = pin_out_heart(cx, hy, &px, &py, &size);
      if (fl_tex && fl_logo && own < 1) splash_heart(px, py - 7 * size / 3.43f, size / 3.43f, 1 - cv_part(own, 0.7f, 1), 1 - own);
      const float land = run(out + PO_THERE, 34), far = cv_out3(land); // (there: a ring goes out from it, and a few little hearts)
      if (land > 0 && land < 1) {
        pop_ring_at(out + PO_THERE, cx, hy + 6, 40, ACC);
        SOFT(1);
        for (int k = 0; k < 8; k++) {
          const float an = k * 0.785f + 0.3f;
          heart(cx + cosf(an) * (34 + 62 * far), hy + 6 + sinf(an) * (30 + 54 * far) - 10 * far, (4 + k % 3 * 1.6f) * (1 - land * land), with_alpha(k & 1 ? ACC : mix_col(ACC, TEXT, 0.45f), (int)(230 * (1 - land))));
        }
      }
    }
    GROUP(shake * 0.3f + px - cx, out ? py - hy - 8 : (1 - in_t) * 24, sc * size, cx, hy + (out ? 8 : 0), own * (out ? 1 : in_t) * (1 - gone));
    SOFT(1);
    glow(cx, hy, 96, with_alpha(ACC, (int)(70 + 90 * hit_)));
    heart(cx, hy, 34, ACC);
    heart(cx - 10, hy - 12, 9, RGBA(255, 255, 255, 50)); // (a glint on it)
  }
  {
    GROUP(shake, (1 - in_t) * 24, 1, 0, 0, in_t * (1 - gone));
    { // the title: the next one coming up under the last as it goes
      static const char *now, *was; static unsigned at;
      const char *t = pin_ok_at ? "Welcome back" : waits ? "Too many tries" : bad > 0.1f ? "Not that one" : "Enter your PIN";
      if (t != now) { was = now && in_t >= 1 ? now : NULL; now = t; at = now_at(); }
      const float u = was ? cv_out3(run(at, 16)) : 1;
      const unsigned tc = red > 0 ? mix_col(TEXT, RED, red) : TEXT;
      if (u < 1) { GROUP(0, -14 * u, 1, 0, 0, 1 - u); title_center(cx, ty, TEXT, 30, was); }
      GROUP(0, 14 * (1 - u), 1, 0, 0, u);
      title_center(cx, ty, tc, 30, t);
    }
    // the dots: each pops in when typed, drops away when taken back or wrong; into the heart, one after another, when right
    int nd = pin.len && !(pin_ok_at && n > pin.len) ? pin.len : n > 4 ? n : 4; // (as many as the PIN has; not known: as typed, at least four)
    for (int k = nd; k < 6; k++) if (pin_dot_gone_at[k] && run(pin_dot_gone_at[k], 16) < 1) nd = k + 1; // (and those still falling)
    const float wide = follow(key_of(41, 2, 0), nd); // (one more: they move apart for it)
    for (int k = 0; k < nd && k < 6; k++) {
      const float dx = cx - dgap * (wide - 1) / 2.0f + k * dgap;
      if (out && frame_no - out < 64 && !(k < n)) { // (a piece of the loading bar, on its way to being a ring)
        GROUP_NONE();
        const float f = (float)(frame_no - out), w = SP_BAR_W / nd, part = cv_soft(cv_part(f, 5, 17)), e = cv_spring(cv_part(f, 13 + k * 2, 53 + k * 2)), round_ = cv_part(e, 0.5f, 1);
        const float len = cv_mix(cv_mix(w, 30, part), 20, e), hi = cv_mix(cv_mix(SP_BAR_H, 18, part), 20, e), r = hi / 2;
        const float mx = cv_mix(cv_mix(W / 2.0f - SP_BAR_W / 2 + w * (k + 0.5f), W / 2.0f + (k - (nd - 1) / 2.0f) * 46, part), dx, e), my = cv_mix(SP_BAR_Y + SP_BAR_H / 2, dy0, e) - 26 * sinf(3.1415927f * cv_01(e));
        SOFT(1);
        // (as the bar was, its fill over its track, till its pieces are apart)
        const float fill = cv_01(splash_f * nd - k), whole = 1 - part;
        if (whole > 0) rrect_round(mx - len / 2, my - r, len, hi, r, with_alpha(RGBA(14, 6, 12, 255), (int)(220 * whole)));
        rrect_round(mx - len / 2, my - r, fmaxf(hi, len * cv_mix(fill, 1, part)), hi, r, with_alpha(mix_col(mix_col(SP_ROSE, RGBA(255, 196, 216, 255), (k + 0.5f) / nd * 0.7f), TEXT, round_), (int)cv_mix(255, 70, round_)));
        if (round_ > 0) circle(mx, my, 8 * cv_out2(round_), with_alpha(BG, (int)(255 * cv_out2(round_))));
        continue;
      }
      const float FLY = 11, went = pin_ok_at ? cv_soft(cv_part(ok_t * OPEN, 1 + k * 1.5f, 11 + k * 1.5f)) : 0;
      SOFT(1);
      circle(dx, dy0, 10, with_alpha(TEXT, (int)(70 * (1 - went))));
      circle(dx, dy0, 8, with_alpha(BG, (int)(255 * (1 - went)))); // (an open ring until it's typed)
      if (k < n && pin_dot_at[k] && run(pin_dot_at[k], FLY) < 1 && !pin_ok_at) {
        // (a digit just typed: a light flies from its key to the dot, on an arc, a trail behind it)
        const int kk = pin_dot_from[k];
        const float u = run(pin_dot_at[k], FLY);
        for (int tr = 4; tr >= 0; tr--) {
          const float e = cv_out2(u - tr * 0.06f);
          circle(cv_mix(pin_kx[kk], dx, e), cv_mix(pin_ky[kk], dy0, e) - sinf(e * 3.14159f) * 60, 8 - tr * 1.3f, with_alpha(tr ? ACC : mix_col(ACC, TEXT, 0.5f), 255 * (5 - tr) / 5));
        }
      } else if (k < n || pin_ok_at) {
        const float u = pin_dot_at[k] ? run(pin_dot_at[k] + (unsigned)FLY, 12) : 1, r = 11 * cv_back(cv_part(u, -0.35f, 1)) * (1 - 0.55f * went); // (it fills as the light lands, a little past its size and back)
        const float x = cv_mix(dx, cx, went), y = cv_mix(dy0, hy, went) - sinf(went * 3.14159f) * 24, a = 1 - cv_part(went, 0.8f, 1);
        if (u < 1) circle(dx, dy0, 10 + 16 * cv_out3(u), with_alpha(ACC, (int)(90 * (1 - u)))); // (a ring goes out as it lands)
        circle(x, y, r, with_alpha(pin_ok_at ? mix_col(ACC, TEXT, 0.4f * cv_bump(went)) : ACC, (int)(255 * a)));
        circle(x - r * 0.27f, y - r * 0.27f, r * 0.32f, RGBA(255, 255, 255, (int)(70 * a)));
      } else if (pin_dot_gone_at[k]) {
        const float g = run(pin_dot_gone_at[k], 16);
        if (g < 1) circle(dx, dy0 + g * g * 34, 11 * (1 - g * 0.8f), with_alpha(mix_col(ACC, RED, red), (int)(255 * (1 - g))));
        else pin_dot_gone_at[k] = 0;
      }
    }
    if (out) { GROUP_NONE(); SOFT(1); splash_bar(SP_BAR_Y, (int)(255 * (1 - run(out + 2, 9)))); } // (the bar itself, thinning away over its pieces)
    if (waits) { // (a bar running down the wait, under the dots)
      const unsigned left = pin_wait_until - frame_no;
      const float in_ = cv_out3(run(pin_fail_at, 24));
      GROUP(-shake, 6 * (1 - in_), 1, 0, 0, in_);
      live();
      SOFT(1);
      rrect_round(cx - 70, dy0 + 22, 140, 4, 2, with_alpha(TEXT, 42));
      rrect_round(cx - 70, dy0 + 22, fmaxf(4, 140 * left / 1800.0f), 4, 2, ACC2);
      char m[48];
      snprintf(m, sizeof m, "wait %u s", left / 60 + 1);
      roll_text(key_of(41, 1, 1), cx, dy0 + 46, ACC2, 13, m, 0.5f);
    }
  }
  // the pad: 1-9, then back, 0, OK; round glass keys that come in one after another and sink under the finger, the
  //  light of the chosen one going from key to key. Right: it dissolves, each key drifting out and shrinking away in turn
  static Spring lx, ly; static unsigned seen;
  const float sx = padx + (pin_sel % 3 - 1) * colx, sy = top + pin_sel / 3 * rowy;
  if (fresh(&seen)) { lx = (Spring){sx, 0}; ly = (Spring){sy, 0}; }
  spring(&lx, sx, 0.42f, 0.85f, 0.1f); spring(&ly, sy, 0.42f, 0.85f, 0.1f);
  Group at[12]; float near[12], pressed[12], sunk[12];
  for (int k = 0; k < 12; k++) {
    const float bx = padx + (k % 3 - 1) * colx, by = top + k / 3 * rowy;
    const unsigned from = out ? out + 16 + (unsigned)(k % 3 * 4 + k / 3 * 5) : pin_shown + (unsigned)(k % 3 * 2 + k / 3 * 3);
    const float in_ = out ? cv_glide(run(from, 50), 6.5f) : cv_out3(run(from, 18));
    const float d = pin_ok_at ? cv_out3(cv_part(ok_t * 1.5f - (k * 7 % 12) * 0.035f, 0, 1)) : 0;
    const int held = !pin_ok_at && ((in.touching && !in.moved && hypotf(in.down_x - bx, in.down_y - by) < 56) || (k == pin_sel && (in.now & SCE_CTRL_CROSS)));
    pin_kx[k] = bx; pin_ky[k] = by;
    pressed[k] = pin_key_at[k] ? 1 - run(pin_key_at[k], 20) : 0; // (1 just pressed, down to 0)
    near[k] = cv_01(1 - hypotf(lx.x - bx, ly.x - by) / 78);
    sunk[k] = sink(key_of(41, 10 + k, 0), held);
    at[k] = grp_with((k % 3 - 1) * 70 * d + (out ? (1 - in_) * 190 : 0), (1 - in_) * (out ? 14 : 36) + (k / 3 - 1.5f) * 50 * d, sunk[k] * (1 - 0.4f * d) * (out ? 0.6f + 0.4f * in_ : 1), bx, by, (out ? cv_out2(run(from, 22)) : in_) * (1 - d));
    GROUP_TO(at[k]);
    if (pressed[k] > 0) { // (a ripple from the key, and little hearts thrown out round it)
      const float e = cv_out3(1 - pressed[k]);
      SOFT(1);
      pin_tex_at(pin_key_tex, bx, by, 1 + e * 0.42f, with_alpha(ACC, (int)(80 * pressed[k])));
      for (int q = 0; q < 6; q++) {
        const float an = q * 1.047f + k, far = PIN_KD / 2.0f + 6 + 28 * e;
        heart(bx + cosf(an) * far, by + sinf(an) * far - 8 * e, 5 * (1 - e * 0.6f), with_alpha(ACC, (int)(220 * pressed[k])));
      }
    }
    if (k == 9 || k == 11) continue;
    pin_tex_at(pin_key_tex, bx, by, 1, with_alpha(mix_col(mix_col(SURF2, ACC, 0.10f), TEXT, 0.25f * pressed[k] + (held ? 0.08f : 0)), 235));
    pin_tex_at(pin_sheen_tex, bx, by, 1, with_alpha(TEXT, 28));
    pin_tex_at(pin_rim_tex, bx, by, 1, with_alpha(TEXT, 64));
  }
  if (!pin_ok_at) { // (the light, over the glass and under the digits: a little smaller the faster it goes)
    const float in_ = cv_out3(run(out ? out + 46 : pin_shown + 14, 18)), v = fminf(0.16f, hypotf(lx.v, ly.v) * 0.006f);
    GROUP_AS(along, out ? at[pin_sel] : grp); // (it comes in with its key)
    GROUP(0, 0, (out ? 1 : sunk[pin_sel]) * (1 - v), lx.x, ly.x, in_);
    pin_tex_at(pin_key_tex, lx.x, ly.x, 1.12f, with_alpha(ACC, 51));
    pin_tex_at(pin_key_tex, lx.x, ly.x, 1, with_alpha(mix_col(mix_col(SURF2, ACC, 0.85f), TEXT, 0.25f * pressed[pin_sel]), 235));
    pin_tex_at(pin_sheen_tex, lx.x, ly.x, 1, with_alpha(TEXT, 28));
    pin_tex_at(pin_rim_tex, lx.x, ly.x, 1, with_alpha(TEXT, 128));
  }
  for (int k = 0; k < 12; k++) {
    const int digit = k != 9 && k != 11;
    GROUP_TO(at[k]);
    text_center(pin_kx[k], pin_ky[k] + (digit ? 14 : 8), mix_col(digit ? TEXT : DIM, INK, pin_ok_at ? 0 : near[k]), digit ? 40 : 24, keys[k]);
    if (!pin_ok_at && in.tap && hypotf(in.tap_x - pin_kx[k], in.tap_y - pin_ky[k]) < 56) { pin_sel = k; in.pressed |= SCE_CTRL_CROSS; in.tap = 0; }
  }
  if (pin_ok_at || pin_asked[0]) return; // (opening, or about to say: no more keys)
  if (in.pressed & SCE_CTRL_RIGHT) pin_sel = pin_sel % 3 == 2 ? pin_sel - 2 : pin_sel + 1;
  if (in.pressed & SCE_CTRL_LEFT) pin_sel = pin_sel % 3 == 0 ? pin_sel + 2 : pin_sel - 1;
  if (in.pressed & SCE_CTRL_DOWN) pin_sel = (pin_sel + 3) % 12;
  if (in.pressed & SCE_CTRL_UP) pin_sel = (pin_sel + 9) % 12;
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_DOWN)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_CROSS) {
    pin_key_at[pin_sel] = now_at();
    if (pin_sel == 9) { if (n) { pin_dot_gone_at[n - 1] = now_at(); pin_typed[n - 1] = 0; } sfx(SFX_BACK); }
    else if (pin_sel == 11) pin_try();
    else if (n < 6) { pin_typed[n] = (char)(pin_sel == 10 ? '0' : '1' + pin_sel); pin_typed[n + 1] = 0; pin_dot_at[n] = now_at(); pin_dot_from[n] = (signed char)pin_sel; sfx_pin_digit(n); } // (each digit a note higher)
    else sfx_nope();
  }
  if ((in.pressed & SCE_CTRL_CIRCLE) && n) { pin_dot_gone_at[n - 1] = now_at(); pin_typed[n - 1] = 0; pin_key_at[9] = now_at(); sfx(SFX_BACK); }
  if (in.pressed & SCE_CTRL_START) pin_try();
  // (all its digits: tried by themselves, once the last one's dot has filled; the decoy's length too.
  //  Each string of digits once at most, and only as digits are added. At a length one of the two PINs has,
  //  it's tried quietly: right opens; wrong counts only at the longest length either has (a decoy shorter
  //  than the PIN no longer cuts the real one off as a wrong try))
  const int tn = (int)strlen(pin_typed), longest = pin.len > pin.decoy_len ? pin.len : pin.decoy_len;
  static int last_n;
  if (tn < last_n) pin_tried[0] = 0;
  last_n = tn;
  char h[65];
  if (!tn || waits || !pin.hash[0] || !(tn == pin.len || tn == pin.decoy_len || (!pin.len && tn >= 4) || tn == 6) || !strcmp(pin_tried, pin_typed)) return;
  if (!pin_hash_of(pin_typed, h) || frame_no - pin_dot_at[tn - 1] <= 12) return;
  snprintf(pin_tried, sizeof pin_tried, "%s", pin_typed);
  if (pin_right(h) || tn == 6 || (longest && tn >= longest)) pin_try(); // (right; or as long as any can be: wrong)
}
// ---------- stats ----------
// Your stats' parts come in from the corner the page opens from, each as the circle's rim gets to it (opened otherwise:
// one after another): carried along by it, off with some way on them and a long glide into their places
static unsigned st_from; // (when the page opened)
static int st_wide;      // (in a circle)
static unsigned st_at(int k, float x, float y) { // (a part at x, y, the k-th: when it sets off)
  return st_from + (unsigned)(!st_wide ? k * 3 : frame_no - st_from > 200 ? 0 : (int)fmaxf(0, round_when(hypotf(W - x, y)) - 9));
}
static Group st_way(unsigned at, float x, float y, float far) {
  const float e = cv_glide(run(at, 58), 7), d = fmaxf(1, hypotf(W - x, y));
  return grp_with(far * (1 - e) * (W - x) / d, -far * (1 - e) * y / d, 0.93f + 0.07f * e, x, y, cv_out2(run(at, 20)));
}
static float st_grow(unsigned at, float n) { return cv_glide(run(at, n), 6); } // (a number counting up, a bar growing)
static void draw_stats(void) {
  title(30, 45, TEXT, 28, "Your stats");
  // (the totals: worked out on opening, and again only if the vault changed, not every frame over
  //  every item)
  static long long views, hearts;
  static double secs;
  static int kinds[3], never, top[5], months[12], month_lbl[12], s_n = -1, s_nviews = -1, s_vgen = -1;
  static unsigned s_frame, flip_at;
  int came = fresh(&s_frame), anew = came || s_n != vault.n || s_nviews != vault.nviews || s_vgen != vgen;
  if (came) { st_from = now_at(); flip_at = 0; st_wide = turn.at && turn.kind == TURN_CIRCLE; }
  if (anew) {
    s_n = vault.n; s_nviews = vault.nviews; s_vgen = vgen;
    views = hearts = 0; secs = 0; never = 0; kinds[0] = kinds[1] = kinds[2] = 0;
    for (int i = 0; i < vault.n; i++) {
      kinds[vault.hot[i].kind < 3 ? vault.hot[i].kind : 0]++;
      if (!lv_views_of(&vault, &vault.items[i])) never++;
    }
    for (int k = 0; k < vault.nviews; k++) { views += vault.views[k].views; hearts += vault.views[k].likes; secs += vault.views[k].seconds; }
    for (int k = 0; k < 5; k++) top[k] = -1;
    for (int i = 0; i < vault.n; i++) {
      long long v = lv_views_of(&vault, &vault.items[i]);
      if (!v) continue;
      for (int k = 0; k < 5; k++) {
        if (top[k] < 0 || v > lv_views_of(&vault, &vault.items[top[k]])) { memmove(&top[k + 1], &top[k], (4 - k) * sizeof *top); top[k] = i; break; }
      }
    }
    // (the last twelve months: how many were added in each; added is yyyymmddhhmmss)
    time_t now = time(NULL);
    struct tm l;
    lv_local_tm(now, &l);
    int ym_now = (l.tm_year + 1900) * 12 + l.tm_mon;
    for (int k = 0; k < 12; k++) { months[k] = 0; month_lbl[k] = (ym_now - 11 + k) % 12; }
    for (int i = 0; i < vault.n; i++) {
      int64_t ad = vault.hot[i].added;
      int y = (int)(ad / 10000000000LL), m = (int)(ad / 100000000LL % 100);
      int idx = y * 12 + (m - 1) - (ym_now - 11);
      if (y > 1900 && m >= 1 && m <= 12 && idx >= 0 && idx < 12) months[idx]++;
    }
  }
  char b[160];
  // two pages: the numbers, and the achievements (a glass switch at the top right; L / R)
  static int ach_page; static Slide lens; static vita2d_texture *was;
  enum { ST_Y0 = 56, ST_Y1 = 470 }; // (what changes between the two: under the title, over the bar)
  {
    const int sw = 300, sx = W - sw - 30, sy = 16;
    rrect(sx, sy, sw, 38, 19, SURF2);
    { SOFT(slide_to(&lens, sx + 3 + ach_page * (sw / 2), sw / 2 - 6)); glass(lens.l.x, sy + 3, lens.r.x - lens.l.x, 32, 0); }
    // (an icon before each label, the pair centred in its half)
    float t0 = text_w(15, "Numbers"), t1 = text_w(15, "Achievements");
    const float on = on_off(key_of(42, 1, 1), ach_page);
    icon_sc("hash", sx + sw / 4 + 10 - t0 / 2 - 14, sy + 19, 0.8f, mix_col(ACC, DIM, on));
    text_center(sx + sw / 4 + 10, sy + 25, mix_col(TEXT, DIM, on), 15, "Numbers");
    icon_sc("crown", sx + sw * 3 / 4 + 10 - t1 / 2 - 14, sy + 19, 0.8f, mix_col(DIM, ACC, on));
    text_center(sx + sw * 3 / 4 + 10, sy + 25, mix_col(DIM, TEXT, on), 15, "Achievements");
    int flip = (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) != 0;
    if (hit(sx, sy, sw / 2, 38) && ach_page) flip = 1;
    if (hit(sx + sw / 2, sy, sw / 2, 38) && !ach_page) flip = 1;
    if (flip) { ach_page = !ach_page; sfx(SFX_TAB); st_from = flip_at = now_at(); st_wide = 0; was = grab_rows(ST_Y0, ST_Y1); }
  }
  // (from the one to the other: sideways, the way the switch goes)
  const float fu = flip_at ? run(flip_at, 34) : 1, fe = cv_glide(fu, 6), dir = ach_page ? 1 : -1;
  if (fu < 1 && was) {
    GROUP(-dir * 90 * fe, 0, 1, 0, 0, 1 - cv_out2(cv_part(fu, 0, 0.45f)));
    vita2d_draw_texture_tint_part(was, 0, ST_Y0, 0, ST_Y0, W, ST_Y1 - ST_Y0, 0xFFFFFFFFu);
    grab_drawn(was);
  } else was = NULL;
  GROUP_AS(flipping, grp_with(dir * 90 * (1 - fe), 0, 1, 0, 0, cv_out2(cv_part(fu, 0.1f, 0.7f))));
  if (ach_page) {
    // the achievements (app/achievements.c's list: those it shows here), a badge each, lit once reached, else a bar to it
    if (loaded_vault && (aw.on || ach_stale())) ach_step(3000); // (a big vault's take a few frames)
    int idx[32], NA = 0;
    for (int k = 0; k < NACH && NA < 32; k++) if (ACH[k].page) idx[NA++] = k;
    const int cols = 5, cw = 172, chh = 122, gx = 30, gy = 70;
    int got = 0;
    for (int j = 0; j < NA; j++) if (ach_done(idx[j])) got++;
    snprintf(b, sizeof b, "%d of %d  \u00b7  streak %d day%s (best %d)", got, NA, cfg.streak_n, cfg.streak_n == 1 ? "" : "s", cfg.streak_best);
    text(30 + text_w(26, "Your stats") + 16, 44, FAINT, 13, b);
    for (int j = 0; j < NA; j++) {
      int k = idx[j];
      const float x = gx + (j % cols) * (cw + 10), y = gy + (j / cols) * (chh + 8);
      const unsigned at = st_at(j, x + cw / 2.0f, y + chh / 2.0f);
      const float grow = st_grow(at + 8, 60);
      if (run(at, 20) <= 0) continue;
      GROUP_TO(st_way(at, x + cw / 2.0f, y + chh / 2.0f, 44));
      double have = ach_have(k), goal = ach_goal(k);
      int done = have >= goal;
      float f = (float)fmin(1, have / goal);
      rrect(x, y, cw, chh, 18, SURF);
      if (done) shade_box(x, y, cw, chh, 18 * 1.25f, 1, chh * 0.6f, with_alpha(ACC, 52), with_alpha(ACC, 0)); // (lit by its badge)
      // (the badge at the left, its name beside it; what it takes under, then a bar or Done)
      float bx = x + 34, by = y + 36;
      const float pop = cv_back(run(at + 9, 26)); // (the badge pops in as its card comes)
      if (done) { SOFT(1); circle(bx, by, (28.5f + 1.5f * wave(0.05f, k)) * pop, with_alpha(ACC, 40)); }
      {
        GROUP(0, 0, 0.5f + 0.5f * pop, bx, by, 1);
        circle(bx, by + 2, 23, RGBA(0, 0, 0, 90));
        circle(bx, by, 23, done ? ACC : SURF2);
        circle(bx, by - 7, 14, RGBA(255, 255, 255, done ? 50 : 18));
        icon(ACH[k].ic, bx, by, done ? RGBA(20, 12, 16, 255) : FAINT);
      }
      text_fit(x + 66, y + 34, done ? TEXT : DIM, 15, ACH[k].name, cw - 74);
      if (done) text(x + 66, y + 54, ACC, 12, "\u2713 Done");
      else { snprintf(b, sizeof b, "%.0f / %.0f", (have < goal ? have : goal) * grow, goal); text(x + 66, y + 54, FAINT, 12, b); }
      text_fit(x + 12, y + 86, FAINT, 11, ACH[k].what, cw - 24);
      rrect_round(x + 12, y + 100, cw - 24, 7, 3.5f, with_alpha(TEXT, 14));
      SOFT(grow < 1);
      rrect_round(x + 12, y + 100, fmaxf(7, (cw - 24) * f * grow), 7, 3.5f, with_alpha(ACC, done ? 255 : 200));
    }
    grp_back_to(&flipping);
    if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); screen = stats_back; }
    draw_bar();
    return;
  }
  // the totals, small, across the top
  {
    char v[4][48];
    const char *nm[4] = {"items", "times opened", "times milked", "spent looking"};
    unsigned at[4];
    double up[4];
    for (int k = 0; k < 4; k++) { at[k] = st_at(k, 138 + k * 228, 91); up[k] = st_grow(at[k] + 5, 72); }
    const double sp = secs * up[3];
    snprintf(v[0], 48, "%d", (int)(vault.n * up[0] + 0.5));
    snprintf(v[1], 48, "%lld", (long long)(views * up[1] + 0.5));
    snprintf(v[2], 48, "%lld", (long long)(hearts * up[2] + 0.5));
    if (secs >= 3600) snprintf(v[3], 48, "%d h %d min", (int)(sp / 3600), (int)sp % 3600 / 60);
    else snprintf(v[3], 48, "%d min", (int)(sp / 60));
    for (int k = 0; k < 4; k++) {
      GROUP_TO(st_way(at[k], 138 + k * 228, 91, 40));
      int x = 30 + k * 228, ty = 60;
      rrect(x, ty, 216, 62, 16, SURF);
      text(x + 16, ty + 32, ACC, 22, v[k]);
      text(x + 16, ty + 52, DIM, 13, nm[k]);
    }
  }
  // added, month by month: twelve bars
  {
    int x0 = 30, y0 = 134, pw = 560, ph = 186;
    const unsigned at = st_at(4, x0 + pw / 2.0f, y0 + ph / 2.0f);
    GROUP_TO(st_way(at, x0 + pw / 2.0f, y0 + ph / 2.0f, 52));
    rrect(x0, y0, pw, ph, 18, SURF);
    icon_sc("calendar", x0 + 26, y0 + 22, 0.85f, ACC);
    text(x0 + 42, y0 + 28, TEXT, 16, "Added, month by month");
    int mx = 1;
    for (int k = 0; k < 12; k++) if (months[k] > mx) mx = months[k];
    static const char *const MON = "JFMAMJJASOND";
    float bw = (pw - 32 - 11 * 10) / 12.0f, base = y0 + ph - 26, hmax = ph - 74;
    for (int k = 0; k < 12; k++) {
      const float up = cv_back(run(at + (unsigned)(9 + (st_wide ? 11 - k : k) * 3), 42)); // (one after another, each a little past its height and back)
      float bx = x0 + 16 + k * (bw + 10), bh = months[k] ? fmaxf(6, hmax * months[k] / mx * fminf(up, 1.06f)) : 3;
      SOFT(up != 1);
      rrect_round(bx, base - hmax, bw, hmax, 6, with_alpha(TEXT, 10));
      rrect_round(bx, base - bh, bw, bh, fminf(6, bh / 2), k == 11 ? ACC : with_alpha(ACC, 150));
      if (months[k]) { snprintf(b, sizeof b, "%d", months[k]); text_center(bx + bw / 2, base - bh - 6, with_alpha(DIM, (int)(255 * cv_01(up))), 11, b); }
      char ml[2] = {MON[month_lbl[k]], 0};
      text_center((int)(bx + bw / 2), (int)base + 18, k == 11 ? TEXT : FAINT, 12, ml);
    }
  }
  // pictures, GIFs, videos: a ring
  {
    int x0 = 602, y0 = 134, pw = 328, ph = 186;
    const unsigned at = st_at(6, x0 + pw / 2.0f, y0 + ph / 2.0f);
    const float round_ = cv_glide(run(at + 8, 76), 5), grow = st_grow(at + 8, 72); // (swept round, one part after another)
    GROUP_TO(st_way(at, x0 + pw / 2.0f, y0 + ph / 2.0f, 46));
    rrect(x0, y0, pw, ph, 18, SURF);
    icon_sc("image", x0 + 26, y0 + 22, 0.85f, ACC);
    text(x0 + 42, y0 + 28, TEXT, 16, "What's in it");
    float ccx = x0 + 86, ccy = y0 + 106, rr = 52;
    int tot = kinds[0] + kinds[1] + kinds[2];
    unsigned col[3] = {ACC, ACC2, mix_col(ACC, TEXT, 0.55f)};
    const char *nm[3] = {"Pictures", "GIFs", "Videos"};
    ring(ccx, ccy, rr, 9, with_alpha(TEXT, 20));
    float from = 0;
    for (int k = 0; k < 3 && tot; k++) {
      float part = kinds[k] / (float)tot * round_, clear = part > 0.999f ? 0 : 10.5f / (6.2832f * rr); // (its round ends drawn in: a gap between one part and the next)
      if (part > 0) arc(ccx, ccy, rr, 9, from + fminf(clear, part / 2 - 0.0005f), from + fmaxf(part - clear, part / 2 + 0.0005f), col[k]);
      from += part;
    }
    snprintf(b, sizeof b, "%d", (int)(tot * grow + 0.5f));
    text_center((int)ccx, (int)ccy + 4, TEXT, 20, b);
    text_center((int)ccx, (int)ccy + 22, FAINT, 11, "in all");
    for (int k = 0; k < 3; k++) {
      int ly = y0 + 62 + k * 34;
      const float in_ = cv_glide(run(at + (unsigned)(14 + k * 6), 40), 6);
      GROUP(18 * (1 - in_), 0, 1, 0, 0, cv_01(in_ * 1.3f));
      circle(x0 + 172, ly - 5, 6, col[k]);
      snprintf(b, sizeof b, "%s  %d", nm[k], kinds[k]);
      text(x0 + 186, ly, TEXT, 14, b);
    }
    snprintf(b, sizeof b, "%d never opened", never);
    text(x0 + 172, y0 + 168, FAINT, 12, b);
  }
  // the most opened, and the categories
  int y = 344;
  {
    GROUP_TO(st_way(st_at(8, 120, y), 120, y, 40));
    icon_sc("eye", 40, y - 6, 0.8f, DIM);
    text(56, y, DIM, 16, "Most opened");
  }
  for (int k = 0; k < 5 && top[k] >= 0; k++) {
    const LvItem *it = &vault.items[top[k]];
    const float ry = y + 20 + k * 24;
    GROUP_TO(st_way(st_at(9 + k, 240, ry) + (unsigned)k * 2, 240, ry, 46));
    snprintf(b, sizeof b, "%lld×", lv_views_of(&vault, it));
    text(30, y + 26 + k * 24, ACC, 14, b);
    text_fit(80, y + 26 + k * 24, TEXT, 14, it->name[0] ? it->name : it->file, 380);
  }
  {
    GROUP_TO(st_way(st_at(8, 560, y), 560, y, 40));
    icon_sc("tag", 500, y - 6, 0.8f, DIM);
    text(516, y, DIM, 16, "Categories");
  }
  int cmax = 1;
  for (int k = 0; k < vault.ncats && k < 5; k++) if (vault.cat_counts[k] > cmax) cmax = vault.cat_counts[k];
  for (int k = 0; k < vault.ncats && k < 5; k++) {
    const float ry = y + 21 + k * 24;
    const unsigned at = st_at(9 + k, 710, ry) + (unsigned)k * 2;
    const float up = st_grow(at + 8, 64), f = vault.cat_counts[k] / (float)cmax * up;
    GROUP_TO(st_way(at, 710, ry, 46));
    SOFT(up < 1);
    rrect_round(490, y + 12 + k * 24, 440, 18, 9, with_alpha(TEXT, 10));
    rrect_round(490, y + 12 + k * 24, fmaxf(18, 440 * f), 18, 9, with_alpha(ACC, 150));
    snprintf(b, sizeof b, "%s  %d", vault.cats[k], vault.cat_counts[k]);
    text(500, y + 26 + k * 24, TEXT, 13, b);
  }
  grp_back_to(&flipping);
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); screen = stats_back; }
  draw_bar();
}
