// The window that says what closed the app, over the first page there is once it has started again, and from Settings: which thread
// it was and where, and what was going on (app/closed.c). A photo of it is all that's needed to put it right; and there, if Comics
// opens with less since then (comics.c, cm_net), all of it can be had again. Compiled inside main.c, after near.c.
#define CL_ID 133
#define CL_W 860
static struct { int up, told; Input in; ObBtn ok, whole; } cl;
static int closed_any(void) { return flag_get(closed_st) && (closed_line[0] || nclosed_did); }
static void closed_open(void) { cm_net_read(); cl.up = 1; sfx(SFX_OPEN); }
static void cl_input(void) { // (before the page under it is drawn: what's pressed and touched is the window's)
  const int page = screen == S_LIBRARY || screen == S_WEB || screen == S_VIDEOS || screen == S_COMICS || screen == S_MANGA || screen == S_SETTINGS;
  if (!cl.told && flag_get(closed_st) == 2 && page && !decoy_session && !win_now.id && frame_no > splash_until + 60) { cl.told = 1; closed_open(); }
  if (cl.up && !page) cl.up = 0;
  if (!cl.up) return;
  cl.in = in;
  in_none(); in.now = 0;
}
static void cl_draw(void) {
  if (!cl.up) return;
  const Input kept = in;
  in = cl.in;
  const int less = cm_least(), n = nclosed_did, x = (W - CL_W) / 2, lines = (closed_line[0] ? 2 : 1) + n, h = 190 + lines * 25 + (less ? 26 : 0), y = (H - h) / 2;
  WINDOW(CL_ID, GO_UP, x, y, CL_W, h);
  popup_backdrop(120, win_up);
  rrect(x, y + 4, CL_W, h, 26, RGBA(0, 0, 0, 90));
  rrect(x, y, CL_W, h, 26, SURF);
  icon("info", x + 36, y + 34, ACC);
  title(x + 58, y + 43, TEXT, 24, "The app closed by itself");
  text(x + 36, y + 74, DIM, 15, "Take a photo of this and pass it on: it says where to look, so it can be put right.");
  const float by = y + 92, bh = lines * 25 + 16;
  rrect(x + 24, by, CL_W - 48, bh, 14, with_alpha(BG, 200));
  float ly = by + 26;
  char m[LV_TRAIL_LINE + 40];
  // (the Vita's own line can be long: cut at its "from")
  const char *from = closed_line[0] ? strstr(closed_line, " from ") : NULL;
  if (closed_line[0]) {
    snprintf(m, sizeof m, "%s \u00b7 %.*s", closed_when, from ? (int)(from - closed_line) : 110, closed_line);
    text_fit(x + 40, ly, TEXT, 15, m, CL_W - 80); ly += 25;
    text_fit(x + 40, ly, TEXT, 15, from ? from + 1 : "", CL_W - 80); ly += 25;
  } else { text_fit(x + 40, ly, DIM, 15, "The Vita has left no report of it. What was going on:", CL_W - 80); ly += 25; }
  for (int k = 0; k < n; k++, ly += 25) { const float e = win_item(k); GROUP(0, 6 * (1 - e), 1, 0, 0, e); text_fit(x + 40, ly, k < 2 ? TEXT : DIM, 15, closed_did[k], CL_W - 80); }
  if (less) text_fit(x + 36, by + bh + 24, DIM, 14, less == 1 ? "For now Comics opens without its custom titles." : less == 2 ? "For now Comics opens without its banner and custom titles." : less == 3 ? "For now Comics shows AniList's rows alone, without its banner and custom titles." : "For now Comics is the main source's own list.", CL_W - 72);
  const float cx = x + CL_W / 2.0f, py = y + h - 58;
  const int all = less && nr_button(&cl.whole, cx + 10, py, 250, "\u25a1  All of Comics again", 0, SCE_CTRL_SQUARE);
  if (nr_button(&cl.ok, less ? cx - 260 : cx - 125, py, 250, "\u2715  Done", 1, SCE_CTRL_CROSS) || (in.pressed & SCE_CTRL_CIRCLE)) { cl.up = 0; sfx(SFX_CLOSE); }
  if (all) { cm_net_whole(); cl.up = 0; sfx(SFX_DONE); say("Comics opens with everything again"); }
  win_done(26);
  in = kept;
}
