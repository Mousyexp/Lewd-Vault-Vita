// Input (buttons, sticks, the rear touchpad; touch.c: the screen's) and the system keyboard.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static unsigned prev_buttons;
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
    if ((m & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) && in.held_ms[b] > 260 && (was <= 260 || (in.held_ms[b] - 260) / 70 != (was - 260) / 70)) in.pressed |= m;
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

  // the rear touchpad: drags only (it's easily touched by the hands holding the Vita: no taps)
  {
    static int bprev, bpx, bpy, moves; // (moves: it has gone somewhere. One that only rests there, as when the Vita's held, says nothing)
    SceTouchData b;
    in.bdx = in.bdy = 0;
    if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &b, 1) >= 0 && b.reportNum > 0) {
      int x = b.report[0].x / 2, y = b.report[0].y / 2;
      if (!bprev) { in.back_x0 = bpx = x; bpy = y; bprev = 1; moves = 0; }
      if (!moves && abs(x - bpx) + abs(y - bpy) > 28) { moves = 1; bpx = x; bpy = y; }
      if (moves) { in.bdx = x - bpx; in.bdy = y - bpy; bpx = x; bpy = y; }
      in.back_on = moves;
    } else { bprev = 0; in.back_on = 0; }
  }
  touch_front();
}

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
  const unsigned literal = 1u << 7 | 1u << 8 | 1u << 10 | 1u << 11 | 1u << 14 | 1u << 17 | 1u << 24 | 1u << 26 | 1u << 27; // (keys and addresses: nothing guessed or made a capital)
  p.option = password || literal >> what & 1 ? SCE_IME_OPTION_NO_AUTO_CAPITALIZATION | SCE_IME_OPTION_NO_ASSISTANCE : 0;
  p.textBoxMode = password ? SCE_IME_DIALOG_TEXTBOX_MODE_PASSWORD : SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
  p.title = ime_title;
  // (an item's tags, hidden ones, keys and addresses as long as they are; names and searches needn't be)
  const unsigned lengthy = 1u << 4 | 1u << 7 | 1u << 8 | 1u << 9 | 1u << 10 | 1u << 11 | 1u << 14 | 1u << 17 | 1u << 24 | 1u << 27;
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
