// Input (buttons, stick, touch) and the system keyboard.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- input ----------
typedef struct {
  unsigned now, pressed, held_ms[32];
  float lx, ly;
  float rx; int r_flick; // the right stick across; a flick of it this frame (-1, 1)
  int touching, tx, ty, tcount, t2x, t2y;
  int multi; // (this touch has had two fingers on at some point: a pinch, not a swipe)
  int tap, tap_x, tap_y, dbl;
  float drag_dx, drag_dy; // since the last frame
  int down_x, down_y, moved, flicked;
  float fvx, fvy;
  unsigned down_frame, last_tap_frame;
  int last_tap_x, last_tap_y;
  float bdx, bdy; // the rear touchpad: how far a finger on it moved since the last frame
  int back_on, back_x0;
  int panic; // (three fingers tapped together: the calculator, at once)
} Input;
static Input in;
static void in_none(void) { in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0; in.ly = 0; in.lx = 0; in.tcount = 0; in.dbl = 0; in.drag_dx = in.drag_dy = 0; in.bdx = in.bdy = 0; } // (something else has the input this frame)
static unsigned prev_buttons;
static int prev_touch, prev_tx, prev_ty;

static void read_input(void) {
  SceCtrlData c;
  sceCtrlPeekBufferPositive(0, &c, 1);
  in.now = c.buttons;
  in.pressed = c.buttons & ~prev_buttons;
  // (the D-pad and L / R, held, press again, twelve times a second, however long the frames are. The others don't:
  //  a ○ held a moment too long went back twice)
  for (int b = 0; b < 32; b++) {
    const unsigned m = 1u << b, was = in.held_ms[b];
    in.held_ms[b] = c.buttons & m ? was + beats * 17 : 0;
    if ((m & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) && in.held_ms[b] > 380 && (was <= 380 || (in.held_ms[b] - 380) / 80 != (was - 380) / 80)) in.pressed |= m;
  }
  prev_buttons = c.buttons;
  in.lx = (c.lx - 128) / 128.0f;
  in.ly = (c.ly - 128) / 128.0f;
  if (fabsf(in.lx) < 0.25f) in.lx = 0;
  if (fabsf(in.ly) < 0.25f) in.ly = 0;
  {
    // (the right stick: a flick across, once, until it's back near the middle)
    static int rlatched;
    in.rx = (c.rx - 128) / 128.0f;
    in.r_flick = 0;
    if (!rlatched && fabsf(in.rx) > 0.65f) { in.r_flick = in.rx > 0 ? 1 : -1; rlatched = 1; }
    else if (rlatched && fabsf(in.rx) < 0.3f) rlatched = 0;
  }

  SceTouchData t;
  // the rear touchpad: drags only (it's easily touched by the hands holding the Vita: no taps)
  {
    static int bprev, bpx, bpy;
    SceTouchData b;
    in.bdx = in.bdy = 0;
    if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &b, 1) >= 0 && b.reportNum > 0) {
      int x = b.report[0].x / 2, y = b.report[0].y / 2;
      if (bprev) { in.bdx = x - bpx; in.bdy = y - bpy; } else in.back_x0 = x;
      bpx = x; bpy = y; bprev = 1;
      in.back_on = 1;
    } else { bprev = 0; in.back_on = 0; }
  }
  sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1);
  in.tap = in.dbl = in.flicked = 0;
  in.panic = 0;
  in.drag_dx = in.drag_dy = 0;
  in.tcount = t.reportNum;
  // the panic tap: three fingers, landing together (within ~150 ms), apart from each other (not a
  // palm), staying put, never a fourth, lifted within half a second. Anything else isn't it, and a
  // touch of two or more fingers is never a tap either.
  {
    static unsigned g0, tri_at;
    static int maxc, tri_ok, px[3], py[3];
    int c = t.reportNum;
    if (c > 0 && !prev_touch) { g0 = frame_no; maxc = 0; tri_ok = 1; tri_at = 0; }
    if (c > maxc) maxc = c;
    if (c > 3) tri_ok = 0;
    if (c == 3 && !tri_at) {
      if (frame_no - g0 > 9) tri_ok = 0;
      tri_at = frame_no;
      for (int k = 0; k < 3; k++) { px[k] = t.report[k].x / 2; py[k] = t.report[k].y / 2; }
      for (int a = 0; a < 3; a++)
        for (int b = a + 1; b < 3; b++)
          if (abs(px[a] - px[b]) + abs(py[a] - py[b]) < 40) tri_ok = 0;
    } else if (c == 3 && tri_at) {
      // (each finger near one of where they landed: the reports' order can change)
      for (int k = 0; k < 3; k++) {
        int near = 0;
        for (int j = 0; j < 3; j++) near |= abs(t.report[k].x / 2 - px[j]) < 24 && abs(t.report[k].y / 2 - py[j]) < 24;
        if (!near) tri_ok = 0;
      }
    }
    if (c == 0 && prev_touch) {
      if (tri_at && tri_ok && maxc == 3 && frame_no - g0 <= 30) in.panic = 1;
      if (maxc >= 2) in.moved = 1; // (no tap from it)
    }
  }
  if (t.reportNum > 0) {
    int x = t.report[0].x / 2, y = t.report[0].y / 2;
    if (t.reportNum > 1) { in.t2x = t.report[1].x / 2; in.t2y = t.report[1].y / 2; }
    // (the finger followed changed: one of a pinch's two lifted, or one more came down. No jump from
    //  one finger's place to the other's: the motion starts again from here)
    static int prev_id, prev_n;
    int rebase = prev_touch && (t.report[0].id != prev_id || (int)t.reportNum != prev_n);
    prev_id = t.report[0].id; prev_n = t.reportNum;
    if (!prev_touch) { in.down_x = x; in.down_y = y; in.moved = 0; in.down_frame = frame_no; in.fvx = in.fvy = 0; in.multi = 0; }
    if (t.reportNum > 1) in.multi = 1;
    if (rebase) { in.fvx = in.fvy = 0; }
    else if (prev_touch) {
      in.drag_dx = x - prev_tx;
      in.drag_dy = y - prev_ty;
      const float keep = decay(0.5f); // (its speed, in pixels a frame of the screen's, whatever this one took)
      in.fvx = in.fvx * keep + in.drag_dx / ft * (1 - keep);
      in.fvy = in.fvy * keep + in.drag_dy / ft * (1 - keep);
    }
    if (abs(x - in.down_x) > 12 || abs(y - in.down_y) > 12) in.moved = 1;
    in.touching = 1;
    in.tx = x; in.ty = y;
    prev_tx = x; prev_ty = y;
    prev_touch = 1;
  } else {
    if (prev_touch) {
      if (!in.moved && frame_no - in.down_frame < 30) {
        in.tap = 1; in.tap_x = prev_tx; in.tap_y = prev_ty;
        if (frame_no - in.last_tap_frame < 18 && abs(prev_tx - in.last_tap_x) < 40 && abs(prev_ty - in.last_tap_y) < 40) { in.dbl = 1; in.last_tap_frame = 0; }
        else { in.last_tap_frame = frame_no; in.last_tap_x = prev_tx; in.last_tap_y = prev_ty; }
      } else if (in.moved) in.flicked = 1;
    }
    in.touching = 0;
    prev_touch = 0;
  }
}
// (a few pixels of slack all round: a finger is wider than a cursor)
#define SLACK 5
static int hit(int x, int y, int w, int h) { return in.tap && in.tap_x >= x - SLACK && in.tap_x < x + w + SLACK && in.tap_y >= y - SLACK && in.tap_y < y + h + SLACK; }

// ---------- the system keyboard ----------
static uint16_t ime_title[64], ime_text[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1], ime_init[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];
static int ime_open, ime_for; // 1 password, 2 search
static int ime_number; // (the next one: digits only)
static void to16(const char *s, uint16_t *out, int cap) {
  int k = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p && k < cap - 1;) {
    unsigned c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { // (past the first 65,536: two halves of it)
      c = ((c & 0x07) << 18 | (p[0] & 0x3F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F)) - 0x10000; p += 3;
      if (k >= cap - 2) break;
      out[k++] = (uint16_t)(0xD800 | (c >> 10 & 0x3FF)); c = 0xDC00 | (c & 0x3FF);
    }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 0x1F) << 6 | (p[0] & 0x3F); p += 1; }
    out[k++] = (uint16_t)c;
  }
  out[k] = 0;
}
static void to8(const uint16_t *s, char *out, int cap) {
  int k = 0;
  for (; *s && k < cap - 4; s++) {
    unsigned c = *s;
    if (c >= 0xD800 && c < 0xE000) { // (two halves: one letter)
      if (c >= 0xDC00 || s[1] < 0xDC00 || s[1] >= 0xE000) continue;
      c = 0x10000 + ((c & 0x3FF) << 10 | (*++s & 0x3FF));
      out[k++] = 0xF0 | c >> 18; out[k++] = 0x80 | ((c >> 12) & 0x3F); out[k++] = 0x80 | ((c >> 6) & 0x3F); out[k++] = 0x80 | (c & 0x3F);
    }
    else if (c < 0x80) out[k++] = (char)c;
    else if (c < 0x800) { out[k++] = 0xC0 | c >> 6; out[k++] = 0x80 | (c & 0x3F); }
    else { out[k++] = 0xE0 | c >> 12; out[k++] = 0x80 | ((c >> 6) & 0x3F); out[k++] = 0x80 | (c & 0x3F); }
  }
  out[k] = 0;
}
static void ime_start(int what, const char *title, const char *initial, int password) {
  SceImeDialogParam p;
  sceImeDialogParamInit(&p);
  to16(title, ime_title, 64);
  to16(initial, ime_init, SCE_IME_DIALOG_MAX_TEXT_LENGTH);
  memset(ime_text, 0, sizeof ime_text);
  p.supportedLanguages = 0;
  p.languagesForced = SCE_FALSE;
  p.type = ime_number ? SCE_IME_TYPE_NUMBER : SCE_IME_TYPE_DEFAULT;
  ime_number = 0;
  p.option = password ? SCE_IME_OPTION_NO_AUTO_CAPITALIZATION | SCE_IME_OPTION_NO_ASSISTANCE : 0;
  p.textBoxMode = password ? SCE_IME_DIALOG_TEXTBOX_MODE_PASSWORD : SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
  p.title = ime_title;
  // (an item's tags, hidden ones, keys and addresses as long as they are; names and searches needn't be)
  const unsigned lengthy = 1u << 4 | 1u << 7 | 1u << 8 | 1u << 9 | 1u << 10 | 1u << 11 | 1u << 14 | 1u << 17 | 1u << 24;
  p.maxTextLength = lengthy >> what & 1 ? SCE_IME_DIALOG_MAX_TEXT_LENGTH : 120;
  p.initialText = ime_init;
  p.inputTextBuffer = ime_text;
  if (sceImeDialogInit(&p) >= 0) { ime_open = 1; ime_for = what; }
}
// 1 and the text when the person pressed Enter, -1 cancelled, 0 still open
static int ime_poll(char *out, int cap) {
  if (!ime_open) return -1;
  SceCommonDialogStatus s = sceImeDialogGetStatus();
  if (s != SCE_COMMON_DIALOG_STATUS_FINISHED) return 0;
  SceImeDialogResult r;
  memset(&r, 0, sizeof r);
  sceImeDialogGetResult(&r);
  sceImeDialogTerm();
  ime_open = 0;
  if (r.button != SCE_IME_DIALOG_BUTTON_ENTER) return -1;
  to8(ime_text, out, cap);
  return 1;
}
