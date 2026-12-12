// The cover: a lock screen over everything (SELECT).
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the cover: a phone's lock screen, nothing of the vault (SELECT, from anywhere) -----
// (a calm wallpaper, the date over a big bold time, three round widgets, the corner buttons and the
//  home bar: it reads as a locked device, not as an app)
static void cov_arc(float cx, float cy, float r, float th, float from, float to, unsigned c) {
  int n = (int)(fabsf(to - from) * r / 2) + 2;
  for (int k = 0; k <= n; k++) { float an = from + (to - from) * k / n; circle(cx + cosf(an) * r, cy + sinf(an) * r, th, c); }
}
static void cov_line(float x0, float y0, float x1, float y1, float th, unsigned c) {
  int n = (int)(hypotf(x1 - x0, y1 - y0) / 1.5f) + 1;
  for (int k = 0; k <= n; k++) circle(x0 + (x1 - x0) * k / n, y0 + (y1 - y0) * k / n, th, c);
}
static void cov_wallpaper(void) {
  // (three stops, deep indigo to violet to a warm dusk, in 4-pixel bands)
  static const float st[3][3] = {{18, 22, 64}, {86, 48, 138}, {226, 120, 128}};
  for (int y = 0; y < H; y += 4) {
    float v = (float)y / H, t = v < 0.55f ? v / 0.55f : (v - 0.55f) / 0.45f;
    const float *p = st[v < 0.55f ? 0 : 1], *q = st[v < 0.55f ? 1 : 2];
    t = t * t * (3 - 2 * t);
    vita2d_draw_rectangle(0, y, W, 4, RGBA((int)(p[0] + (q[0] - p[0]) * t), (int)(p[1] + (q[1] - p[1]) * t), (int)(p[2] + (q[2] - p[2]) * t), 255));
  }
  // (soft lights drifting very slowly)
  static const unsigned lc[4] = {RGBA(255, 150, 190, 3), RGBA(120, 140, 255, 3), RGBA(255, 190, 140, 3), RGBA(190, 120, 255, 3)};
  float t = frame_no * 0.004f;
  for (int b = 0; b < 4; b++) {
    float bx = W * (0.15f + 0.24f * b) + sinf(t * (0.7f + b * 0.2f) + b * 2.1f) * 90;
    float by = H * (b % 2 ? 0.8f : 0.35f) + cosf(t * (0.6f + b * 0.15f) + b) * 60;
    for (int k = 0; k < 22; k++) circle(bx, by, (230 - k * 10), lc[b]); // (many faint rings: no edges)
  }
  for (int y = 0; y < 150; y += 4) vita2d_draw_rectangle(0, y, W, 4, RGBA(0, 0, 0, (int)(50 * (1 - y / 150.0f)))); // (the text above reads)
}
static void draw_cover_screen(void) {
  static unsigned seen, open_at;
  if (frame_no - seen > 2) open_at = frame_no;
  seen = frame_no;
  float u = fminf(1, (frame_no - open_at) / 20.0f), e = 1 - (1 - u) * (1 - u) * (1 - u);
  int A = (int)(255 * e);
  cov_wallpaper();
  time_t now = time(NULL);
  struct tm l;
  lv_local_tm(now, &l);
  unsigned wh = RGBA(255, 255, 255, A), soft = RGBA(255, 255, 255, 215 * A / 255);
  // the status bar: battery and Wi-Fi at the right, the lock in the middle
  int pc = scePowerGetBatteryLifePercent();
  if (pc < 0 || pc > 100) pc = 100;
  int chg = scePowerIsBatteryCharging();
  {
    char b[8];
    snprintf(b, sizeof b, "%d%%", pc);
    float bx = W - 52, by = 18;
    rrect_round(bx, by, 30, 14, 4, RGBA(255, 255, 255, 110 * A / 255));
    rrect_round(bx + 31, by + 4, 2.5f, 6, 1, RGBA(255, 255, 255, 110 * A / 255));
    rrect_round(bx + 2, by + 2, 26 * pc / 100.0f, 10, 3, pc <= 20 && !chg ? RGBA(255, 80, 80, A) : chg ? RGBA(90, 214, 120, A) : wh);
    text(bx - 8 - text_w(15, b), by + 13, wh, 15, b);
    icon("wifi", bx - 22 - text_w(15, b) - 12, by + 7, wh);
  }
  icon("lock", W / 2, 34 - (1 - e) * 10, soft);
  // the date over the time
  static const char *days[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *months[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  char d[48], tm_s[8];
  snprintf(d, sizeof d, "%s, %s %d", days[l.tm_wday % 7], months[l.tm_mon % 12], l.tm_mday);
  float rise = (1 - e) * 18;
  for (int o = 0; o < 2; o++) text_center(W / 2 + o, (int)(98 + rise), soft, 23, d);
  snprintf(tm_s, sizeof tm_s, "%d:%02d", l.tm_hour, l.tm_min);
  int tw = text_w(150, tm_s);
  for (int o = 0; o < 6; o++) for (int v = 0; v < 3; v++) text(W / 2 - tw / 2 - 3 + o, (int)(230 + rise) + v, wh, 150, tm_s); // (bold: drawn a few pixels apart)
  // three round widgets: the battery, a small clock face, the calendar
  float wy = 318 + rise, gap = 96;
  unsigned glassc = RGBA(255, 255, 255, 40 * A / 255), dim = RGBA(255, 255, 255, 70 * A / 255);
  for (int k = 0; k < 3; k++) circle(W / 2 + (k - 1) * gap, wy, 34, glassc);
  {
    float cx = W / 2 - gap;
    cov_arc(cx, wy, 26, 2.2f, 0, 6.2832f, dim);
    if (pc > 0) cov_arc(cx, wy, 26, 2.2f, -1.5708f, -1.5708f + 6.2832f * pc / 100, chg ? RGBA(90, 214, 120, A) : wh);
    char b[8];
    snprintf(b, sizeof b, "%d", pc);
    for (int o = 0; o < 2; o++) text_center((int)cx + o, (int)wy + 6, wh, 16, b);
  }
  {
    float cx = W / 2;
    for (int k = 0; k < 12; k++) { float an = k * 0.5236f; circle(cx + cosf(an) * 25, wy + sinf(an) * 25, k % 3 ? 1.0f : 1.6f, k % 3 ? dim : soft); }
    float mh = (l.tm_min + l.tm_sec / 60.0f) * 0.10472f - 1.5708f, hh = ((l.tm_hour % 12) + l.tm_min / 60.0f) * 0.5236f - 1.5708f;
    cov_line(cx, wy, cx + cosf(hh) * 13, wy + sinf(hh) * 13, 1.8f, wh);
    cov_line(cx, wy, cx + cosf(mh) * 20, wy + sinf(mh) * 20, 1.3f, wh);
    float sh = l.tm_sec * 0.10472f - 1.5708f;
    cov_line(cx, wy, cx + cosf(sh) * 21, wy + sinf(sh) * 21, 0.6f, RGBA(255, 150, 120, A));
    circle(cx, wy, 2.6f, wh);
  }
  {
    float cx = W / 2 + gap;
    static const char *ab[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    text_center((int)cx, (int)wy - 6, RGBA(255, 120, 120, A), 13, ab[l.tm_wday % 7]);
    char b[4];
    snprintf(b, sizeof b, "%d", l.tm_mday);
    for (int o = 0; o < 2; o++) text_center((int)cx + o, (int)wy + 19, wh, 26, b);
  }
  // the corner buttons and the home bar
  unsigned btn = RGBA(20, 16, 40, 110 * A / 255);
  circle(64, H - 56, 25, btn);
  icon("moon", 64, H - 56, wh);
  circle(W - 64, H - 56, 25, btn);
  icon("camera", W - 64, H - 56, wh);
  rrect_round(W / 2 - 70, H - 14, 140, 5, 2.5f, RGBA(255, 255, 255, 220 * A / 255));
}

// The Vita going to sleep and waking: afterwards the network's connections and the video player's
// open file may be dead, so the videos close and the connections start afresh.
static volatile int woke, going_away;
static pthread_mutex_t settings_mx = PTHREAD_MUTEX_INITIALIZER;
// (the settings and the slideshow's plan written now if they're waiting: the app may be frozen, or
//  closed from the LiveArea, any moment after the PS button)
static void prog_flush(int now); // (manga_ui.c: where each comic was left)
