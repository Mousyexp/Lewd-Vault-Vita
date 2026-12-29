// Subtitles (core/subs.c): ASS, WebVTT and SRT read into lines, which are there when, and where the files lie
#include "../src/core/subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static LvSubs *of(const char *t) { return lv_subs_read(t, strlen(t)); }
static const char ASS[] =
  "\xEF\xBB\xBF[Script Info]\r\nPlayResX: 1920\r\nPlayResY: 1080\r\n\r\n[V4+ Styles]\r\n"
  "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\r\n"
  "Style: Default,Lato,81,&H00FFFFFF,&H00FFFFFF,&H00000000,&H96000000,0,0,0,0,100,100,0,0,1,3,2,2,45,45,60,1\r\n"
  "Style: Over,Lato,81,&H00FFFFFF,&H00FFFFFF,&H00000000,&H96000000,0,0,0,0,100,100,0,0,1,3,2,8,45,45,60,1\r\n"
  "[Events]\r\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n"
  "Dialogue: 0,0:00:05.00,0:00:07.50,Default,,0,0,0,,Then, slowly,\\Nthe {\\i1}ferry{\\i0} left.\r\n"
  "Comment: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,not a line\r\n"
  "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,Good morning.\r\n"
  "Dialogue: 1,0:00:01.00,0:00:03.00,Default,,0,0,0,,{\\blur3}Good morning.\r\n"          // (the same on another layer)
  "Dialogue: 0,0:00:02.00,0:00:04.00,Over,,0,0,0,,HARBOUR\r\n"
  "Dialogue: 0,0:00:06.00,0:00:06.04,Default,,0,0,0,,{\\pos(900,300)\\fscx120\\frz12}SIGN\r\n" // (set into the picture)
  "Dialogue: 0,0:00:08.00,0:00:09.00,Default,,0,0,0,,{\\pos(900,300)}Ferry times\r\n"
  "Dialogue: 0,0:00:08.00,0:00:09.00,Default,,0,0,0,,{\\p1}m 0 0 l 10 0 10 10{\\p0}\r\n"
  "Dialogue: 0,0:00:08.50,0:00:09.50,Default,,0,0,0,,{\\an8}Up here\r\n"
  "Dialogue: 0,0:00:12.00,0:00:11.00,Default,,0,0,0,,backwards\r\n"
  "Dialogue: 0,bad,0:00:11.00,Default,,0,0,0,,no time\r\n"
  "Dialogue: 0,0:00:20.00,0:00:21.00,Default,,0,0,0,,{open\r\n";
int main(void) {
  LvSubs *s = of(ASS);
  int l[8];
  CHECK(s && s->n == 5, "the lines there are: %d", s ? s->n : -1);
  if (s && s->n == 5) {
    CHECK(!strcmp(s->l[0].text, "Good morning.") && s->l[0].from == 1000 && s->l[0].to == 3000 && !s->l[0].top, "the first: %d to %d [%s]", s->l[0].from, s->l[0].to, s->l[0].text);
    CHECK(!strcmp(s->l[1].text, "HARBOUR") && s->l[1].top, "one whose style is at the head");
    CHECK(!strcmp(s->l[2].text, "Then, slowly,\nthe ferry left."), "its commas, its rows, none of its codes: [%s]", s->l[2].text);
    CHECK(!strcmp(s->l[3].text, "Ferry times") && s->l[3].top, "put into the upper half");
    CHECK(!strcmp(s->l[4].text, "Up here") && s->l[4].top, "said to be at the head");
    CHECK(s->longest == 2500, "the longest: %d", s->longest);
    CHECK(lv_subs_at(s, 999, l, 8) == 0 && lv_subs_at(s, 1000, l, 8) == 1 && l[0] == 0, "from its first moment on");
    CHECK(lv_subs_at(s, 2500, l, 8) == 2 && l[0] == 0 && l[1] == 1, "two at once, in order");
    CHECK(lv_subs_at(s, 3000, l, 8) == 1 && l[0] == 1 && lv_subs_at(s, 4000, l, 8) == 0, "gone at its end");
    CHECK(lv_subs_at(s, 9000, l, 1) == 1 && lv_subs_at(s, 1000000, l, 8) == 0 && lv_subs_at(s, -5, l, 8) == 0, "after the last, and before the first");
  }
  lv_subs_free(s);
  s = of("WEBVTT\n\nNOTE by hand\n\n1\n00:01.000 --> 00:02.500 line:0%\n<i>Good</i> &amp; early\n\nsecond\n01:00:03.000 --> 01:00:04.000 align:middle\n- One\n- Two\n\n00:05.000 --> 00:06.000\n\n00:07.000 --> 00:08.000 line:90%\nLast");
  CHECK(s && s->n == 3, "WebVTT: %d", s ? s->n : -1);
  if (s && s->n == 3) {
    CHECK(!strcmp(s->l[0].text, "Good & early") && s->l[0].top && s->l[0].from == 1000 && s->l[0].to == 2500, "the first: [%s] %d", s->l[0].text, s->l[0].top);
    CHECK(!strcmp(s->l[1].text, "Last") && !s->l[1].top, "one near the foot: [%s]", s->l[1].text);
    CHECK(!strcmp(s->l[2].text, "- One\n- Two") && s->l[2].from == 3603000, "with hours: [%s] %d", s->l[2].text, s->l[2].from);
  }
  lv_subs_free(s);
  s = of("1\r\n00:00:01,000 --> 00:00:02,250\r\n{\\an8}Good morning\r\n\r\n2\r\n00:00:02,260 --> 00:00:03,000\r\n{\\an8}Good morning\r\n\r\n");
  CHECK(s && s->n == 1 && s->l[0].top && s->l[0].to == 3000 && !strcmp(s->l[0].text, "Good morning"), "SRT, the same words again right after: one line");
  lv_subs_free(s);
  CHECK(!of("") && !of("<html><body>not here</body></html>") && !lv_subs_read(NULL, 0), "none in it");
  // (cut anywhere, and with any one byte another: never a crash, and what's read is in order)
  static char t[sizeof ASS];
  srand(7);
  for (int k = 0; k < 4000; k++) {
    size_t n = k < (int)sizeof ASS ? (size_t)k : sizeof ASS - 1;
    memcpy(t, ASS, sizeof ASS);
    if (k >= (int)sizeof ASS) for (int j = 0; j < 6; j++) t[rand() % (sizeof ASS - 1)] = (char)rand();
    char *own = malloc(n ? n : 1); // (its own size: read past, it's seen)
    memcpy(own, t, n);
    s = lv_subs_read(own, n);
    free(own);
    for (int i = 1; s && i < s->n; i++) CHECK(s->l[i].from >= s->l[i - 1].from && s->l[i].to > s->l[i].from, "in order");
    if (s) lv_subs_at(s, rand() % 30000, l, 8);
    lv_subs_free(s);
  }
  char u[300];
  CHECK(lv_subs_url("https://str.example.net/2023/Some.Show/E03/x264.720p.mp4", u, sizeof u) && !strcmp(u, "https://str.example.net/2023/Some.Show/E03/eng.ass"), "HStream: %s", u);
  CHECK(lv_subs_url("https://cdn.hentaverse.com/uploads/videos/0b50/renditions/720p.mp4", u, sizeof u) && !strcmp(u, "https://cdn.hentaverse.com/uploads/videos/0b50/subtitles/en.vtt"), "Hentaverse: %s", u);
  CHECK(!lv_subs_url("https://cdn.example.net/renditions/720p.mp4", u, sizeof u) && !lv_subs_url("http://a.b/x264.720p.mp4", u, sizeof u) && !lv_subs_url(NULL, u, sizeof u) && !lv_subs_url("https://str.example.net/a/x264.720p.mp4", u, 20), "none of theirs");
  CHECK(lv_subs_may("https://hstream.moe/hentai/some-show-3") && lv_subs_may("https://hentaverse.com/video/some-show-3") && !lv_subs_may("https://hstream.moe/search") && !lv_subs_may(NULL), "which pages have them");
  puts(bad ? "subs: FAILED" : "subs: all passed");
  return bad != 0;
}
