// (part of tests/player_test.c: each test plays something and looks at what was shown and heard)

// ---- plain playing ----
static void whole_film(const char *name, double f, double secs, int uneven) {
  if (!open_it(name, f, 0)) return;
  play(secs + 2);
  int s = first_shot(0), e = s + (int)(secs * 59.94) - 30;
  CHECK(s < 25 && shot[s].num == 0, "%s: picture %d first, after %d screens", name, shot[s].num, s);
  in_sync(s + 2, e, name);
  smooth(s + 6, e, uneven, name);
  if (V->as >= 0) sound_whole(first_heard(0), name);
  CHECK(lv_video_ended(V), "%s hasn't ended", name);
  CHECK(shot[nshot - 1].num >= (int)(secs * f) - 4, "%s: ended on picture %d", name, shot[nshot - 1].num);
  CHECK(llabs((int64_t)lv_video_duration(V) - (int64_t)(secs * 1000)) < 60, "%s: %d ms long", name, (int)lv_video_duration(V));
  close_it();
}
static void t_film(void) { whole_film("a.mov", 30, 12, 4); }
static void t_dual(void) { whole_film("dual.mov", 30, 12, 4); } // (two sounds, silence first: the Japanese one's heard, all of it)
static void t_index_last(void) { whole_film("end.mov", 30, 12, 4); }
static void t_offset(void) { // (its times start at 7 s: played, and said, from 0)
  if (!open_it("offset.mkv", 30, 0)) return;
  play(4);
  int s = first_shot(0);
  CHECK(s < 25 && shot[s].num == 0 && shot[s].pos < 40, "picture %d first, after %d screens, at %d ms", shot[s].num, s, (int)shot[s].pos);
  in_sync(s + 2, nshot, "offset"); smooth(s, nshot, 3, "offset");
  lv_video_seek(V, 6000);
  play(1);
  CHECK(shot[nshot - 1].num > 180 && shot[nshot - 1].num < 215, "a seek to 6 s came to picture %d", shot[nshot - 1].num);
  in_sync(nshot - 25, nshot, "offset after a seek");
  close_it();
}
// (every picture rate: shown evenly: 24 a second goes 2, 3, 2, 3 screens; 25 2, 2, 3, 2, 3...)
static void t_rates(void) {
  whole_film("r24000_1001.mov", 24000 / 1001.0, 8, 3);
  whole_film("r24.mov", 24, 8, 5);
  whole_film("r25.mov", 25, 8, 9);
  whole_film("r30000_1001.mov", 30000 / 1001.0, 8, 2);
  whole_film("r50.mov", 50, 8, 9);
}
// (even motion: at rates whose pictures don't last a whole number of screens, each is seen for equally
//  long all the same, the two of a change mixed; the others aren't mixed, and never slip: fifty seconds
//  of 60 a second on a screen of 59.94 left one out three times)
static void t_even_motion(void) {
  static const struct { const char *name; double fps; int mixes; } m[] = {{"r24000_1001.mov", 24000 / 1001.0, 1}, {"r24.mov", 24, 1}, {"r25.mov", 25, 1}, {"r50.mov", 50, 1}, {"a.mov", 30, 0}, {"long60.mov", 60, 0}, {"r30000_1001.mov", 30000 / 1001.0, 0}};
  for (int k = 0; k < 7; k++) {
    int whole = m[k].fps == (int)m[k].fps;
    if (!open_it(m[k].name, m[k].fps, 0)) return;
    CHECK(V->per_s == (whole ? 48048 : 48000), "%s: %d samples a second", m[k].name, V->per_s);
    play(k == 5 ? 49 : 7);
    static double on[4000];
    memset(on, 0, sizeof on);
    // (the clock settles on the sound's in its first second or two: at 60 a second that may leave one picture out, once)
    int a = first_shot(0) + (k == 5 ? 150 : 60), mixed = 0, last = 0;
    if (k == 5) CHECK(look(first_shot(0) + 1, a).skipped <= 1, "%s: %d left out as it begins", m[k].name, look(first_shot(0) + 1, a).skipped);
    for (int s = a; s < nshot; s++) {
      if (shot[s].num < 0 || shot[s].num >= 3990) continue;
      on[shot[s].num] += 1 - shot[s].much;
      if (shot[s].mix < 0) continue;
      CHECK(abs(shot[s].mix - shot[s].num) == 1, "%s: picture %d mixed with %d", m[k].name, shot[s].num, shot[s].mix);
      on[shot[s].mix] += shot[s].much;
      mixed++;
    }
    last = shot[nshot - 1].num;
    double even = 59.94 / m[k].fps * (whole ? 1.001 : 1), lo = 1e9, hi = 0;
    for (int n = shot[a].num + 2; n < last - 1; n++) { lo = fmin(lo, on[n]); hi = fmax(hi, on[n]); }
    if (getenv("LV_SHOW")) printf("%s: a picture is seen for %.2f to %.2f screens (%.2f is even), %d of %d mixed\n", m[k].name, lo, hi, even, mixed, nshot - a);
    CHECK((mixed > 0) == m[k].mixes, "%s: %d screens mixed", m[k].name, mixed);
    CHECK(lo > even - (m[k].mixes ? 0.25 : 0.01) && hi < even + (m[k].mixes ? 0.25 : 0.01), "%s: a picture is seen for %.2f to %.2f screens, %.2f is even", m[k].name, lo, hi, even);
    in_sync(a, nshot, m[k].name);
    if (m[k].mixes) { // (standing still it's one picture, sharp)
      lv_video_pause(V, 1);
      play(0.1);
      a = nshot;
      play(0.5);
      for (int s = a; s < nshot; s++) CHECK(shot[s].mix < 0, "%s: mixed while it's paused", m[k].name);
    }
    close_it();
  }
  lv_video_even = 0; // (switched off: as it is)
  if (!open_it("r24.mov", 24, 0)) return;
  CHECK(V->per_s == 48000, "slower with it off");
  play(4);
  for (int s = 0; s < nshot; s++) CHECK(shot[s].mix < 0, "mixed with it off");
  close_it();
  lv_video_even = 1;
}
// (every rate there is, every kind of video and of file, big and small, decoded by the chip or not: evenly)
static void t_evenly(void) {
  static const struct { const char *name; double fps, secs; } m[] = {
    {"r24000_1001.mov", 24000 / 1001.0, 7}, {"r24.mov", 24, 7}, {"r25.mov", 25, 7}, {"a.mov", 30, 9}, {"r30000_1001.mov", 30000 / 1001.0, 7}, {"r50.mov", 50, 7}, {"r60.mov", 60, 7}, {"r60000_1001.mov", 60000 / 1001.0, 7},
    {"vp9.mkv", 30, 8}, {"mp4v.avi", 30, 8}, {"big.mkv", 30, 5}, {"tall.mkv", 30, 5}, {"wide.mov", 30, 3.5}, {"up.mov", 30, 3.5}, {"low.mov", 24, 5}, {"ten.mov", 30, 1.7}, {"refs9.mov", 30, 5}, {"four.mkv", 30, 2.6},
    {"hevc.mp4", 30, 3.6}, {"av1.webm", 30, 3.6}, {"ms.avi", 30, 3.6}, {"wm.mkv", 30, 3.6}, {"m2.mkv", 30, 3.6}, {"flv.mkv", 30, 3.6}, {"mj.avi", 30, 3.6}, {"h263.mkv", 30, 3.6}, {"flv.flv", 30, 3.6}, {"mpeg.mpg", 30, 3.6},
    {"wm.wmv", 30, 3.6}, {"h264.ts", 30, 3.6}, {"h264.flv", 30, 3.6}, {"mute.mov", 30, 6}, {"offset.mkv", 30, 8},
    {"dv.avi", 30, 3.6}, {"pro.mov", 30, 3.6}, {"rle.mov", 30, 3.6}, {"huff.avi", 30, 3.6}, {"ut.avi", 30, 3.6}, {"cram.avi", 30, 3.6}, {"rle.avi", 30, 3.6}, {"svq.mov", 30, 3.6}, {"h261.mkv", 30, 3.6}, {"screen.flv", 30, 3.6}, {"dnx.mov", 30, 3.6}, {"h264dts.mkv", 30, 3.6}, {"h264hd.mkv", 30, 3.6}, {"h264latm.ts", 30, 3.6}, {"disc.mpg", 30, 3.6}};
  for (int k = 0; k < (int)(sizeof m / sizeof *m); k++) {
    if (access(media(m[k].name), F_OK)) continue;
    if (!open_it(m[k].name, m[k].fps, 0)) continue;
    play(m[k].secs);
    const int a = first_shot(0) + (m[k].secs > 5 ? 90 : 30);
    smooth(a, nshot, 9, m[k].name);
    close_it();
  }
}
// (more pictures than the hardware, or the processor, has time for: some are left out, evenly, and none stands there for long)
static void t_too_many(void) {
  static const struct { const char *name; double fps; int hw, us; double secs; } m[] = {{"wide60.mov", 60, 1, 25000, 3.7}, {"sixty.mov", 60, 1, 19000, 12}, {"sixty.mov", 60, 1, 29000, 12}, {"wide.mov", 30, 1, 31000, 3.7}, {"longgop.mov", 30, 1, 40000, 11},
    {"sixty.mov", 60, 0, 19000, 12}, {"sixty.mov", 60, 0, 23000, 12}, {"longgop.mov", 30, 0, 40000, 11}};
  for (int k = 0; k < (int)(sizeof m / sizeof *m); k++) {
    hw_unknown(); avc_last_us = 0;
    dec_us = dec_key_us = soft_us = m[k].us;
    fps = m[k].fps; nshot = nheard = 0; room_was = room[1];
    V = lv_video_open_as(media(m[k].name), NULL, NULL, 0, m[k].hw ? 0 : 2);
    CHECK(V && V->sw && !V->hw == !m[k].hw, "%s didn't open as it should", m[k].name);
    if (!V) return;
    play(m[k].secs);
    char what[90]; snprintf(what, sizeof what, "%s, %d us each %s", m[k].name, m[k].us, m[k].hw ? "by the chip" : "in software");
    const int from = m[k].secs > 5 ? nshot - 300 : first_shot(0) + 75;
    held_most(from, nshot - 20, 5, what);
    in_sync(from, nshot - 20, what);
    close_it();
  }
  dec_us = 7000; dec_key_us = 15000; soft_us = 9000;
}
// (twice and four times as fast, by a decoder that hardly has the time for it as it is: as fast as it goes, evenly on, with
//  nothing that stands still. least: how fast that must be, percent)
static void t_fast(void) {
  static const struct { const char *name; double fps; int hw, us; double secs; int least[2]; } m[] = {
    {"a.mov", 30, 1, 7000, 4, {190, 340}}, {"a.mov", 30, 1, 14000, 4, {190, 320}}, {"longgop.mov", 30, 1, 14000, 4, {190, 320}}, {"longgop.mov", 30, 1, 25000, 4, {190, 190}}, {"sixty.mov", 60, 1, 7000, 6, {190, 340}}, {"sixty.mov", 60, 1, 14000, 6, {190, 210}},
    {"r24.mov", 24, 1, 25000, 2.4, {185, 220}}, {"a.mov", 30, 0, 24000, 4, {190, 195}}, {"longgop.mov", 30, 0, 24000, 4, {190, 195}}, {"vp9.mkv", 30, 0, 14000, 4, {190, 215}}, {"vp9.mkv", 30, 0, 24000, 4, {135, 135}}, {"vp9.mkv", 30, 0, 32000, 4, {95, 95}},
    {"mute.mov", 30, 1, 25000, 2.4, {185, 175}}, {"mp4v.avi", 30, 0, 30000, 4, {105, 100}}};
  for (int k = 0; k < (int)(sizeof m / sizeof *m); k++) for (int sp = 200; sp <= 400; sp *= 2) {
    hw_unknown(); avc_last_us = 0;
    dec_us = dec_key_us = soft_us = m[k].us;
    fps = m[k].fps; nshot = nheard = 0; room_was = room[1];
    V = lv_video_open_as(media(m[k].name), NULL, NULL, 0, m[k].hw ? 0 : 2);
    CHECK(V && V->sw && !V->hw == !m[k].hw, "%s didn't open as it should", m[k].name);
    if (!V) return;
    play(1.5);
    lv_video_set_speed(V, sp);
    const int a = nshot;
    play(m[k].secs * 200 / sp);
    char what[90]; snprintf(what, sizeof what, "%s at %d%%, %d us each %s", m[k].name, sp, m[k].us, m[k].hw ? "by the chip" : "in software");
    int still = 0, run = 0, most = 0, back = 0;
    for (int q = a + 1; q < nshot; q++) {
      const double d = pic_ms(shot[q].num) - pic_ms(shot[q - 1].num);
      if (d < 0.5) { still++; if (++run > most) most = run; } else run = 0;
      back += d < -0.01;
    }
    const double went = (pic_ms(shot[nshot - 1].num) - pic_ms(shot[a].num)) / ((nshot - 1 - a) * LV_SCREEN_MS) * 100;
    if (getenv("LV_SHOW")) printf("%s: %d of %d screens with nothing new, %d in a row at most, %d back; it went at %.0f%%\n", what, still, nshot - a, most, back, went);
    // (one for each screen where they come that fast; else none stays for long: four times as fast, a slow one shows only those the others need)
    CHECK(!back && most <= (sp == 400 && m[k].us >= 30000 ? 8 : 3) && (m[k].us > 14000 || still <= (nshot - a) / 12) && went >= m[k].least[sp == 400] && went < sp * 1.05, "%s: %d of %d screens with nothing new, %d in a row, %d back, at %.0f%%", what, still, nshot - a, most, back, went);
    close_it();
  }
  dec_us = 7000; dec_key_us = 15000; soft_us = 9000;
}
// (a clip told to go round no more: to the end of this round, though it's been read some rounds further, and there it
//  stops, its sound too; and told so and back again on the way, it goes on as if nothing had been said)
static void t_loop_off(void) {
  static const char *const names[] = {"clip.mov", "vp9.mkv"};
  static const int n[] = {60, 360};
  for (int m = 0; m < 2; m++) for (int round = 0; round < 2; round++) {
    if (!open_it(names[m], 30, 1)) return;
    const double len = n[m] / 30.0;
    play(len * round + len * 0.6);
    lv_video_set_loop(V, 0);
    int a = nshot;
    play(len * 0.4 + 1.2);
    CHECK(lv_video_ended(V), "%s: not at its end", names[m]);
    CHECK(shot[nshot - 1].num == n[m] - 1, "%s: it stopped at %d of %d", names[m], shot[nshot - 1].num, n[m]);
    for (int k = a + 1; k < nshot; k++) if (shot[k].num < shot[k - 1].num) { CHECK(0, "%s: from %d back to %d", names[m], shot[k - 1].num, shot[k].num); break; }
    CHECK(heard[nheard - 1].media == -1 && heard[nheard - 20].media == -1, "%s: its sound goes on", names[m]);
    lv_video_set_loop(V, 1);
    lv_video_seek(V, 0);
    a = nshot;
    play(len + 1);
    CHECK(!lv_video_ended(V) && shot[nshot - 1].num < 45, "%s: at %d, round again", names[m], shot[nshot - 1].num);
    in_sync(nshot - 20, nshot, names[m]);
    lv_video_set_loop(V, 0); play(0.2); lv_video_set_loop(V, 1);
    int back = 0;
    for (int k = 0; k < (int)(len * 1.5 * 59.94); k++) { play(1 / 59.94); back += shot[nshot - 1].num < shot[nshot - 2].num; }
    CHECK(back >= 1 && back <= 2 && !lv_video_ended(V), "%s: round %d times, off and on again", names[m], back);
    close_it();
  }
}
// (the Vita slept: a file that was open can't be read any more. It's opened again by itself, and nothing's missed; and
//  one opened anew, stopped, and sent to where it was, shows that picture and stays on it until it's let go on)
static void t_woke(void) {
  static const char *const names[] = {"a.mov", "vp9.mkv"};
  for (int m = 0; m < 2; m++) {
    if (!open_it(names[m], 30, 0)) return;
    for (int k = 0; k < 3; k++) {
      play(2);
      const int none = open("/dev/null", O_RDONLY);
      dup2(none, fileno(V->lf.f));
      close(none);
    }
    play(4);
    smooth(first_shot(0) + 30, nshot - 20, 4, names[m]);
    in_sync(first_shot(0) + 30, nshot - 20, names[m]);
    close_it();
    if (!open_it(names[m], 30, 1)) return;
    lv_video_pause(V, 1);
    lv_video_seek(V, 5000);
    play(1.5);
    const int at = shot[nshot - 1].num;
    CHECK(abs(at - 150) <= 2 && lv_video_paused(V), "%s: stopped on %d, not on 150", names[m], at);
    play(1);
    CHECK(shot[nshot - 1].num == at, "%s: it went on by itself, to %d", names[m], shot[nshot - 1].num);
    lv_video_pause(V, 0);
    play(2);
    CHECK(abs(shot[nshot - 1].num - at - 60) <= 4, "%s: on from %d, two seconds later at %d", names[m], at, shot[nshot - 1].num);
    close_it();
  }
}
// (a download that comes little faster than it plays, at twice the speed: slower then, never stopping to wait)
static void t_fast_coming(void) {
  static const double comes[] = {1.4, 1.7, 2.6};
  for (int m = 0; m < 3; m++) {
    if (!grow_it("vp9.mkv", 30, 12, comes[m], 60000, 0)) { grow_end(); continue; }
    play(2.5);
    lv_video_set_speed(V, 200);
    const int a = nshot;
    play(4);
    int waits = 0, still = 0;
    for (int k = a + 1; k < nshot; k++) { waits += shot[k].buf; still += shot[k].num == shot[k - 1].num; }
    const double went = (pic_ms(shot[nshot - 1].num) - pic_ms(shot[a].num)) / ((nshot - 1 - a) * LV_SCREEN_MS) * 100;
    if (getenv("LV_SHOW")) printf("coming at %.1f: %d screens waiting, %d with nothing new, at %.0f%%\n", comes[m], waits, still, went);
    const int own = (int)((nshot - a) * (1 - went / 200)); // (thirty a second, faster than that: not one for each screen)
    CHECK(waits <= 6 && still <= 24 + own && went > (comes[m] < 1.5 ? 115 : comes[m] < 2 ? 140 : 185), "coming at %.1f: %d screens waiting, %d with nothing new, at %.0f%%", comes[m], waits, still, went);
    grow_end();
  }
}
static void t_rate60(void) { whole_film("r60000_1001.mov", 60000 / 1001.0, 8, 3); whole_film("r60.mov", 60, 8, 4); }
static void t_vp9(void) { whole_film("vp9.mkv", 30, 12, 4); }
static void t_mpeg4(void) { late_by = 33.3; whole_film("mp4v.avi", 30, 12, 4); late_by = 0; } // (an AVI's times are those of the decoding: a picture later with B-frames)
static void t_vp8_big(void) { whole_film("big.mkv", 30, 6, 4); }
static void t_vp8_tall(void) { whole_film("tall.mkv", 30, 6, 4); }
static void beeps_in(int a, int least, const char *what) { // (a beep with every thirtieth picture: heard with it)
  int n = 0;
  for (int k = 1; k < nheard; k++) {
    if (heard[k].loud < 0 || heard[k - 1].loud >= 0) continue;
    int64_t t = heard[k].at + (int64_t)heard[k].loud * 1000 / 48;
    if (t < shot[a].at + 200000 || t > shot[nshot - 1].at - 200000) continue;
    double best = 1e9;
    for (int q = a + 1; q < nshot; q++) if (shot[q].num % 30 == 0 && shot[q].num != shot[q - 1].num && fabs((double)(t - shot[q].at)) < fabs(best * 1000)) best = (double)(t - shot[q].at) / 1000;
    CHECK(best > 0 && best < 45, "%s: a beep %.1f ms after its picture", what, best);
    n++;
  }
  CHECK(n >= least, "%s: %d beeps", what, n);
}
static void t_beeps(void) { // (sound as real videos have it: AAC of 44.1 kHz, Opus; both begin a little early, by themselves)
  static const char *const names[] = {"beeps.mp4", "beeps.webm"};
  for (int m = 0; m < 2; m++) {
    if (!open_it(names[m], 30, 0)) return;
    play(5.5);
    beeps_in(first_shot(0), 4, names[m]);
    int a = nshot;
    lv_video_seek(V, 9500);
    play(6);
    while (a < nshot && shot[a].num < 284) a++;
    beeps_in(a, 4, "beeps after a seek");
    lv_video_seek(V, 18200);
    play(3);
    CHECK(lv_video_ended(V), "%s hasn't ended", names[m]);
    close_it();
  }
}
static void t_mute(void) { // (no sound: by the wall clock)
  if (!open_it("mute.mov", 30, 0)) return;
  play(10);
  int s = first_shot(0);
  smooth(s, s + 7 * 60, 3, "no sound");
  CHECK(lv_video_ended(V), "hasn't ended");
  close_it();
}

static void t_quiet(void) { // (the Vita turned all the way down: not a sample of it is sent; turned up again, it's all where it should be)
  LvVolumes l = {-1, -1, 0};
  CHECK(!lv_quiet_by(&l, -1, -1), "quiet, and nothing says so");
  CHECK(lv_quiet_by(&l, 0, 12), "turned down as it starts: not quiet");
  CHECK(!lv_quiet_by(&l, 0, 13), "a headset turned up: still quiet");
  CHECK(!lv_quiet_by(&l, 1, 13) && lv_quiet_by(&l, 0, 13), "turned down: not quiet");
  if (!open_it("a.mov", 30, 0)) return;
  play(2);
  quiet_now = 1; play(0.1);
  const int a = nheard; play(2);
  for (int k = a; k < nheard; k++) CHECK(heard[k].media == -1, "a block that isn't silent, %d after", k - a);
  CHECK(nheard - a > 80, "%d blocks in two seconds", nheard - a);
  quiet_now = 0; play(0.1);
  const int b = nshot; play(2);
  in_sync(b, nshot, "turned up again"); smooth(b, nshot, 3, "turned up again");
  close_it();
}

// ---- round and round ----
static void t_loop(void) {
  if (!open_it("clip.mov", 30, 1)) return;
  play(15);
  int s = first_shot(0), rounds = 0, longest = 0, run = 0, silent = 0;
  for (int k = s + 1; k < nshot; k++) {
    CHECK(shot[k].pos >= 0 && shot[k].pos < 2000, "at %d ms of a clip of 2000", (int)shot[k].pos);
    if (shot[k].num < shot[k - 1].num) { rounds++; CHECK(shot[k - 1].num == 59 && shot[k].num == 0, "round again from picture %d to %d", shot[k - 1].num, shot[k].num); }
    else CHECK(shot[k].num <= shot[k - 1].num + 1, "picture %d after %d", shot[k].num, shot[k - 1].num);
    run = shot[k].num == shot[k - 1].num ? run + 1 : 0;
    if (k > s + 6 && run + 1 > longest) longest = run + 1;
  }
  for (int k = first_heard(0) + 1; k < nheard; k++) silent += heard[k].media == -1;
  CHECK(rounds == 7, "%d rounds in 15 s", rounds);
  CHECK(longest <= 3, "a picture stood for %d screens", longest);
  CHECK(!silent, "%d silent blocks of sound", silent);
  CHECK(!lv_video_ended(V), "a loop ended");
  int last = nshot - 1; // (in step still, after seven rounds)
  while (shot[last].num < 40 || shot[last].num > 45) last--;
  in_sync(last - 60, last, "loop, the last round");
  lv_video_seek(V, 1500); // (and a seek in it)
  play(0.5);
  CHECK(shot[nshot - 1].num >= 44 && shot[nshot - 1].num < 59, "a seek to 1.5 s came to picture %d", shot[nshot - 1].num);
  play(4);
  CHECK(!lv_video_ended(V) && shot[nshot - 1].pos < 2000, "after a seek the loop is at %d ms", (int)shot[nshot - 1].pos);
  close_it();
}
static void loop_of(const char *name, double f, double secs, int pictures) { // (its sound shorter, or longer)
  if (!open_it(name, f, 1)) return;
  play(secs * 2.6);
  int back = 0, at = 0;
  for (int k = 1; k < nshot; k++) if (shot[k].num < shot[k - 1].num) { back++; at = k; CHECK(shot[k - 1].num == pictures - 1 && shot[k].num == 0, "%s: round again from %d to %d", name, shot[k - 1].num, shot[k].num); }
  CHECK(back == 2, "%s: %d rounds", name, back);
  if (back == 2) in_sync(at + 4, nshot, name);
  close_it();
}
static void t_loop_uneven(void) { loop_of("shortsnd.mov", 30, 6, 180); loop_of("longsnd.mov", 30, 5, 90); }
static void t_loop_soft(void) { loop_of("tall.mkv", 30, 6, 180); }

// ---- sound that isn't there ----
static void t_short_sound(void) { // (the picture used to stop where the sound ran out)
  if (!open_it("shortsnd.mov", 30, 0)) return;
  play(8);
  int s = first_shot(0);
  in_sync(s + 2, s + 110, "short sound");
  smooth(s, s + (int)(5.8 * 59.94), 5, "short sound");
  CHECK(lv_video_ended(V), "hasn't ended");
  close_it();
}
static void t_long_sound(void) {
  if (!open_it("longsnd.mov", 30, 0)) return;
  play(4);
  CHECK(!lv_video_ended(V), "ended with its sound still to come");
  play(3);
  CHECK(lv_video_ended(V), "hasn't ended");
  sound_whole(first_heard(0), "long sound");
  int64_t last = 0;
  for (int k = 0; k < nheard; k++) if (heard[k].media >= 0) last = heard[k].media;
  CHECK(last > 4.9 * 48000, "the sound stopped at %.2f s", (double)last / 48000);
  close_it();
}
static void t_hole(void) { // (two seconds of it missing: the sound after it used to come two seconds early)
  if (!open_it("hole.mkv", 30, 0)) return;
  play(10);
  int s = first_shot(0);
  in_sync(s + 2, s + 110, "before the hole");
  in_sync(s + 260, s + 440, "after the hole");
  smooth(s, s + 440, 4, "a hole in the sound");
  close_it();
}
static void t_late_sound(void) {
  if (!open_it("latesnd.mkv", 30, 0)) return;
  play(8);
  int s = first_shot(0);
  CHECK(s < 40, "started after %d screens", s);
  smooth(s, s + 420, 4, "sound from 3 s on");
  in_sync(s + 200, s + 420, "sound from 3 s on");
  close_it();
}

// ---- seeking ----
// (from asking until its picture's there; the pictures shown from there on; in step after)
static int seek_and_look(int64_t to, double most_secs, const char *what) {
  int a = nshot, was = shot[nshot - 1].num;
  lv_video_seek(V, to);
  play(most_secs + 1.5);
  int k = a, shown = -1;
  for (; k < nshot; k++) {
    if (shot[k].num == was && shown < 0) { CHECK(llabs(shot[k].pos - to) < 2 || shot[k].num >= 0, "%s", what); continue; }
    if (shown < 0) shown = k;
    if (pic_ms(shot[k].num) >= (double)to - 75) break;
  }
  CHECK(k < nshot && k - a <= most_secs * 59.94, "%s: to %d ms: %d screens until its picture", what, (int)to, k - a);
  CHECK(shot[k].num >= 0 && pic_ms(shot[k].num) < (double)to + 60, "%s: to %d ms: picture %d (%d ms)", what, (int)to, shot[k].num, (int)pic_ms(shot[k].num));
  if (getenv("LV_DUMP")) {
    printf("to %d: ", (int)to);
    for (int q = k > a + 2 ? k - 2 : a; q < k + 24 && q < nshot; q++) printf("%d%s(%.0f) ", shot[q].num, shot[q].buf ? "b" : "", heard_ms(shot[q].at) < 0 ? -1 : heard_ms(shot[q].at));
    printf("\n");
  }
  in_sync(k + 8, nshot, what);
  smooth(k + 1, nshot, 4, what);
  return k - a;
}
static void seeks_in(const char *name, double f, double secs, double most_secs) {
  if (!open_it(name, f, 0)) return;
  play(1);
  int worst = 0;
  for (int n = 0; n < 12; n++) { int t = seek_and_look(rand_to((int)(secs * 1000) - 3500), most_secs, name); if (t > worst) worst = t; }
  if (getenv("LV_SHOW")) printf("%s: %s: at most %d screens until a seek's picture\n", test, name, worst);
  close_it();
}
static void t_seek(void) { seeks_in("a.mov", 30, 12, 0.6); }
static void t_seek_long(void) { seeks_in("longgop.mov", 30, 12, 2.2); } // (one key frame in the whole film)
static void t_seek_no_times(void) { hw_times = 0; seeks_in("a.mov", 30, 12, 0.6); }
static void t_seek_vp9(void) { seeks_in("vp9.mkv", 30, 12, 1.0); }
static void t_seek_mpeg4(void) { late_by = 33.3; seeks_in("mp4v.avi", 30, 12, 0.8); }
static void t_seek_paused(void) { // (the picture there is shown, and stays; no sound; on from there)
  static const char *const names[] = {"a.mov", "vp9.mkv", "mp4v.avi"};
  for (int m = 0; m < 3; m++) {
    late_by = m == 2 ? 33.3 : 0;
    if (!open_it(names[m], 30, 0)) return;
    play(1);
    lv_video_pause(V, 1);
    play(0.5);
    for (int n = 0; n < 5; n++) {
      int64_t to = 500 + rand_to(9000);
      int h = nheard;
      lv_video_seek(V, to);
      play(1);
      double at = pic_ms(shot[nshot - 1].num);
      CHECK(at > (double)to - 80 && at < (double)to + 45, "%s, paused: a seek to %d ms shows %d ms", names[m], (int)to, (int)at);
      for (; h < nheard; h++) CHECK(heard[h].media == -1, "sound while paused");
      CHECK(!lv_video_buffering(V), "waiting for nothing");
    }
    int a = nshot;
    lv_video_pause(V, 0);
    play(1.5);
    in_sync(a + 5, nshot, names[m]);
    smooth(a, nshot, 3, names[m]);
    close_it();
  }
  late_by = 0;
}
static void t_seek_soon(void) { // (asked for at once, several at once: the last counts)
  if (!open_it("a.mov", 30, 0)) return;
  for (int k = 0; k < 6; k++) { lv_video_seek(V, 1000 + k * 1500); if (k & 1) screen_goes_by(); }
  play(1.5);
  CHECK(shot[nshot - 1].num > 255 && shot[nshot - 1].num < 315, "picture %d after seeks up to 8.5 s", shot[nshot - 1].num);
  in_sync(nshot - 30, nshot, "seeks at once");
  lv_video_seek(V, 12000); // (the end: played out from half a second before)
  play(2);
  CHECK(lv_video_ended(V), "a seek to the end doesn't end");
  lv_video_seek(V, 2000); // (and back from it)
  CHECK(!lv_video_ended(V), "still at the end after a seek back");
  play(1);
  in_sync(nshot - 30, nshot, "back from the end");
  close_it();
}

// ---- pausing, speeds ----
static void t_pause(void) {
  if (!open_it("a.mov", 30, 0)) return;
  play(2);
  for (int n = 0; n < 4; n++) {
    lv_video_pause(V, 1);
    int a = nshot, h = nheard;
    play(0.7 + n * 0.21);
    CHECK(shot[nshot - 1].num <= shot[a].num + 1, "from picture %d to %d while paused", shot[a].num, shot[nshot - 1].num);
    for (h += 2; h < nheard; h++) CHECK(heard[h].media == -1, "sound while paused");
    int b = nshot;
    lv_video_pause(V, 0);
    play(1.3);
    CHECK(shot[b + 4].num <= shot[b - 1].num + 3, "from picture %d to %d on going on", shot[b - 1].num, shot[b + 4].num);
    in_sync(b + 5, nshot, "after a pause"); smooth(b + 4, nshot, 3, "after a pause");
  }
  close_it();
}
static void t_speed(void) {
  static const char *const names[] = {"a.mov", "vp9.mkv", "mute.mov", "clip.mov", "longgop.mov"};
  for (int m = 0; m < 5; m++) {
    const int round = m == 3; // (two seconds, over and over: read several rounds ahead by the time its sound is wanted again)
    if (!open_it(names[m], 30, round)) return;
    play(1);
    for (int sp = 200; sp <= 400; sp *= 2) {
      lv_video_set_speed(V, sp);
      play(0.4); // (it gets there in a moment, not at once)
      int a = nshot;
      play(0.6);
      int gone = shot[nshot - 1].num - shot[a].num, want = 30 * 6 / 10 * sp / 100;
      if (!round) CHECK(gone > want * 8 / 10 && gone < want * 12 / 10, "%s: %d pictures in 0.6 s at %d%%", names[m], gone, sp);
    }
    int at = shot[nshot - 1].num, a = nshot;
    lv_video_set_speed(V, 100);
    play(m == 2 ? 1.5 : 2);
    // (back at its usual speed it goes right on, nothing stands still, and its sound is there again within half a second)
    if (!round) CHECK(shot[a + 30].num >= at - 2 && shot[a + 30].num < at + 40, "%s: from picture %d to %d on slowing down", names[m], at, shot[a + 30].num);
    if (!round) {
      held_most(a + 1, nshot, 4, names[m]);
      smooth(nshot - 30, nshot, 2, names[m]);
    }
    for (int n = 0; n < 2; n++) {
      int none = 0;
      for (int k = n ? nshot - 60 : a + 30; k < nshot && V->as >= 0; k++) {
        const double h = heard_ms(shot[k].at);
        none = h < 0 ? none + 1 : 0;
        CHECK(none < (round ? 4 : 1), "%s: no sound %d screens after", names[m], k - a); // (the block with the end of a round and the start of the next has no one time)
        if (none && round) continue;
        if (none) break;
        if (round && shot[k].num != shot[k - 1].num) { const double off = fmod(pic_ms(shot[k].num) - h + 3000, 2000) - 1000; CHECK(off > -2 && off < 44, "%s: a picture %.1f ms ahead of the sound", names[m], off); }
      }
      if (V->as >= 0 && !round) in_sync(nshot - 45, nshot, names[m]);
      if (n) break;
      // (and twice as fast for a moment, again and again)
      if (!round) { lv_video_seek(V, 1000); play(1); }
      for (int k = 0; k < 4; k++) { lv_video_set_speed(V, 200); play(0.12 + 0.2 * k); lv_video_set_speed(V, 100); play(0.05 + 0.13 * k); }
      play(1.5);
    }
    close_it();
  }
}

// (twice as fast its sound's there too: hardly a block without, where the pictures are, and again and again; round and round;
//  after a skip; and back at the usual speed it goes on from there)
static void t_fast_sound(void) {
  static const struct { const char *name; int round, usual; } m[] = {{"a.mov", 0, 1}, {"vp9.mkv", 0, 1}, {"longgop.mov", 0, 1}, {"clip.mov", 1, 1}, {"a.mov", 0, 0}, {"vp9.mkv", 1, 1}};
  for (int k = 0; k < (int)(sizeof m / sizeof *m); k++) {
    if (!open_it(m[k].name, 30, m[k].round)) return;
    if (m[k].usual) play(0.7);
    for (int part = 0; part < 2; part++) {
      lv_video_set_speed(V, 200);
      play(0.5);
      const int a = nshot, h = nheard;
      play(m[k].round ? 14 : 1.6); // (round and round, for longer than it's read ahead)
      int none = 0, with = 0, near_ = 0; double worst = 0;
      for (int q = h; q < nheard - 1; q++) none += heard[q].media == -1;
      for (int q = a; q < nshot; q++) {
        const double at = heard_ms(shot[q].at);
        if (at < 0 || shot[q].num < 0) continue;
        double off = pic_ms(shot[q].num) - at;
        if (m[k].round) { const double len = strcmp(m[k].name, "clip.mov") ? 12000 : 2000; off = fmod(off + 10 * len + len / 2, len) - len / 2; }
        with++; near_ += off > -40 && off < 100;
        if (fabs(off - 30) > fabs(worst)) worst = off - 30;
      }
      if (getenv("LV_SHOW")) printf("%s, %d: %d of %d blocks silent; %d of %d pictures near their sound, %.0f ms at worst\n", m[k].name, part, none, nheard - h, near_, with, worst);
      CHECK(none <= (nheard - h) / 25 + 1, "%s twice as fast: %d of %d blocks silent", m[k].name, none, nheard - h);
      CHECK(with > (nshot - a) / 2 && near_ > with * 8 / 10, "%s twice as fast: %d of %d pictures near their sound", m[k].name, near_, with);
      lv_video_set_speed(V, 100);
      const int b = nheard;
      play(1.2);
      none = 0;
      for (int q = b; q < nheard - 1; q++) none += heard[q].media == -1;
      CHECK(none <= (m[k].round ? 4 : 2), "%s at its usual speed again: %d of %d blocks silent", m[k].name, none, nheard - b);
      if (!m[k].round) { in_sync(nshot - 30, nshot, m[k].name); smooth(nshot - 24, nshot, 2, m[k].name); }
      if (!part) { lv_video_seek(V, 1500); play(0.6); }
    }
    // (stopped while it's fast: silence; and faster still, there's none)
    lv_video_set_speed(V, 200); play(0.4); lv_video_pause(V, 1); play(0.2);
    int q = nheard; play(0.4);
    for (; q < nheard; q++) CHECK(heard[q].media == -1, "%s: heard while it's stopped", m[k].name);
    lv_video_pause(V, 0); lv_video_set_speed(V, 400); play(0.2);
    for (q = nheard, play(0.3); q < nheard; q++) CHECK(heard[q].media == -1, "%s: heard at four times the speed", m[k].name);
    lv_video_set_speed(V, 100); play(1.5);
    if (!m[k].round && !lv_video_ended(V)) in_sync(nshot - 20, nshot, m[k].name);
    close_it();
  }
}
// ---- dragging the bar ----
static void t_scrub(void) {
  static const char *const names[] = {"a.mov", "vp9.mkv"};
  for (int m = 0; m < 2; m++) {
    if (!open_it(names[m], 30, 0)) return;
    play(1);
    int a = nshot, h = nheard, seen = 0, far = 0;
    for (int k = 0; k <= 120; k++) { // (from 1 s to 9 s in two seconds)
      lv_video_scrub(V, 1000 + k * 8000 / 120);
      screen_goes_by();
      if (k > 20) { int off = (int)llabs((int64_t)pic_ms(shot[nshot - 1].num) - (1000 + k * 8000 / 120)); if (off > far) far = off; }
    }
    for (int k = a + 1; k < nshot; k++) seen += shot[k].num != shot[k - 1].num;
    CHECK(seen >= 12, "%s: %d pictures seen in two seconds of dragging", names[m], seen);
    CHECK(far < 3500, "%s: a picture %d ms from the finger", names[m], far);
    for (h += 2; h < nheard; h++) CHECK(heard[h].media == -1, "sound while dragging");
    for (int k = 0; k < 60; k++) { lv_video_scrub(V, 9000); screen_goes_by(); } // (the finger resting: on to the very place)
    CHECK(fabs(pic_ms(shot[nshot - 1].num) - 9000) < 60, "%s: at rest on 9 s, picture %d", names[m], shot[nshot - 1].num);
    int b = nshot;
    lv_video_seek(V, 9000);
    play(1.5);
    int k = b;
    while (k < nshot && shot[k].num <= shot[b - 1].num) k++;
    CHECK(k - b < 12, "%s: %d screens until it went on", names[m], k - b);
    in_sync(b + 14, nshot, names[m]); smooth(b + 14, nshot, 3, names[m]);
    if (getenv("LV_SHOW")) printf("%s: %s: %d pictures seen in 2 s, at most %d ms off, on after %d screens\n", test, names[m], seen, far, k - b);
    close_it();
  }
}

// ---- too slow ----
static void t_slow_decoding(void) { // (the sound goes on whole; pictures are left out, and it never falls far behind)
  static const char *const names[] = {"a.mov", "vp9.mkv", "mp4v.avi"};
  for (int m = 0; m < 2; m++) {
    dec_us = dec_key_us = soft_us = m ? 55000 : 60000;
    if (!open_it(names[m], 30, 0)) return;
    play(13);
    int s = first_shot(0), seen = 0, stood = 0, longest = 0;
    double far = 0;
    for (int k = s + 60; k < s + 600; k++) {
      double h = heard_ms(shot[k].at);
      if (h >= 0) far = fmax(far, h - pic_ms(shot[k].num));
      if (shot[k].num != shot[k - 1].num) { seen++; stood = 0; } else if (++stood > longest) longest = stood;
    }
    sound_whole(first_heard(0), names[m]);
    if (getenv("LV_SHOW")) printf("%s: %s: %d pictures in 9 s, at most %.0f ms behind, one stood for %d screens\n", test, names[m], seen, far, longest);
    CHECK(seen > 90 && far < 2200 && longest < 80, "%s: %d pictures in 9 s, %.0f ms behind, one stood for %d screens", names[m], seen, far, longest);
    close_it();
  }
}
static void t_card_stops(void) { // (the memory card busy for a second and a half: read ahead, nothing's seen or heard of it)
  static const char *const names[] = {"a.mov", "vp9.mkv"};
  for (int m = 0; m < 2; m++) {
    if (!open_it(names[m], 30, 0)) return;
    play(5);
    int a = nshot, h = nheard;
    card_stops = 1500000;
    play(4);
    smooth(a, nshot, 2, names[m]);
    sound_whole(h, names[m]);
    close_it();
  }
}
static void t_busy_decoder(void) { // (now and then a picture takes three times as long: five are ready ahead)
  if (!open_it("a.mov", 30, 0)) return;
  play(2);
  int a = nshot;
  for (int k = 0; k < 8; k++) { dec_us = 80000; play(0.05); dec_us = 7000; play(0.8); }
  smooth(a, nshot, 2, "a decoder busy now and then");
  close_it();
}
static void t_breaks_down(void) { // (the hardware refuses every packet from one on, or takes them and gives nothing back, as after a sleep: started anew, the picture goes on from the next key frame, the sound never stopping)
  for (int how = 1; how <= 2; how++) {
    if (!open_it("a.mov", 30, 0)) return;
    play(3.2);
    int made = hw.made, h = nheard, broke = nshot;
    hw_broken = how;
    play(3.4);
    CHECK(hw.made == made + 1 && !lv_video_failed(V), "broken down (%d): started %d times%s", how, hw.made - made, lv_video_failed(V) ? ", and given up on" : "");
    int a = nshot - 30;
    play(2);
    in_sync(a, nshot, "after it broke down"); smooth(a, nshot, 3, "after it broke down");
    sound_whole(h, "while it was broken down");
    int still = 0, most = 0;
    for (int k = broke; k < nshot; k++) { still = shot[k].num == shot[k - 1].num ? still + 1 : 0; if (still > most) most = still; }
    CHECK(most < (how == 1 ? 60 : 180), "broken down (%d): the picture stood still for %d screens", how, most); // (key frames are two seconds apart: the next, or, known a second later, the one after)
    seek_and_look(1000, 1, "after it broke down");
    close_it();
  }
  // (and none to be had any more: said, for the screen to go on in the system player)
  if (!open_it("a.mov", 30, 1)) return;
  play(2);
  hw_broken = hw_gone = 1;
  int k = 0;
  while (!lv_video_failed(V) && k < 15) { play(1); k++; }
  CHECK(k >= 4 && k < 12, "no hardware any more: known after %d s", k);
  hw_broken = hw_gone = 0;
  close_it();
}
// ---- the memory it plays in ----
static void t_no_room(void) { // (none of the main memory in one piece, and video memory short: fewer frames, at worst in main memory; none at all: it doesn't open)
  static const int left[] = {60 << 20, 20 << 20, 13 << 20, 9 << 20};
  for (int m = 0; m < 4; m++) {
    room[1] = left[m]; room[2] = 0;
    if (!open_it("vp9.mkv", 30, 0)) return;
    CHECK(V->npic >= 6 && room[1] >= (left[m] < 9 << 20 ? left[m] : 9 << 20), "%d frames, %d MB of video memory left of %d", V->npic, room[1] >> 20, left[m] >> 20);
    play(4);
    int s = first_shot(0);
    CHECK(s < 40, "started after %d screens", s);
    in_sync(s + 6, nshot, "little video memory"); smooth(s + 6, nshot, 4, "little video memory");
    seek_and_look(6000, 1.2, "little video memory");
    close_it();
  }
  room[1] = 9 << 20; room[2] = room[3] = 0;
  V = lv_video_open(media("vp9.mkv"), NULL, 0);
  CHECK(!V, "opened without memory for a picture");
  V = lv_video_open(media("a.mov"), NULL, 0);
  CHECK(!V && !hw.lib && !hw.c, "opened without memory for the hardware");
  sleep_us(150000);
  lv_video_pool_trim();
  CHECK(!nthreads && !nconds && !nblocks, "%d threads, %d conditions, %d blocks left of videos that didn't open", nthreads, nconds, nblocks);
}
static void t_own_memory(void) { // (video after video, all in the piece of main memory nothing else uses: no video memory taken, however little there is)
  room[1] = 1 << 20;
  static const char *const names[] = {"a.mov", "vp9.mkv", "clip.mov", "a.mov", "tall.mkv", "a.mov"};
  for (int m = 0; m < 6; m++) {
    if (!open_it(names[m], 30, 0)) return;
    CHECK(room[1] == 1 << 20, "%s: %d KB of video memory taken", names[m], ((1 << 20) - room[1]) / 1024);
    CHECK(V->npic >= 10, "%s: %d frames", names[m], V->npic);
    CHECK(names[m][0] != 'a' || (V->hw && V->chip->nv12), "%s: not in hardware, or not as NV12", names[m]);
    CHECK(nblocks <= 6, "%s: %d blocks, for the decoder and the pictures", names[m], nblocks);
    play(1.5);
    int s = first_shot(0);
    CHECK(s < 25, "%s: started after %d screens", names[m], s);
    in_sync(s + 2, nshot, names[m]); smooth(s + 6, nshot, 3, names[m]);
    close_it();
  }
  CHECK(lv_video_room(0) == 0, "it says it needs %d MB of video memory", (int)(lv_video_room(0) >> 20));
}
static void t_nv12(void) { // (what the hardware can do with NV12, found out: in either memory, in one, in none, or saying so and not doing it)
  static const struct { int does, nv12, places; } way[] = {{3, 1, LV_VM_PIECE | LV_VM_VIDEO}, {2, 1, LV_VM_PIECE | LV_VM_VIDEO}, {1, 1, LV_VM_VIDEO}, {0, 0, LV_VM_VIDEO}, {-1, 0, LV_VM_VIDEO}};
  for (int m = 0; m < 5; m++) {
    hw_nv12 = way[m].does;
    hw_unknown();
    if (!open_it("a.mov", 30, 0)) return;
    CHECK(avc_as.nv12 == way[m].nv12 && avc_as.places == way[m].places, "hardware %d: NV12 %d, memory %d", way[m].does, avc_as.nv12, avc_as.places);
    CHECK(V->npic >= 8, "hardware %d: %d frames", way[m].does, V->npic);
    play(3);
    int s = first_shot(0);
    in_sync(s + 2, nshot, "NV12 or not"); smooth(s + 6, nshot, 3, "NV12 or not");
    if (way[m].nv12) CHECK(V->rgb->gxm_tex.fmt == SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0 && yuv_is[0] == SCE_GXM_YUV_PROFILE_BT601_STANDARD, "a small picture's colours aren't BT.601's");
    close_it();
  }
}
// (in whichever order the hardware hands its pictures over, and whosever time it puts on them: every one's shown when it's due,
//  none before one that comes ahead of it. A Vita that hands each over as soon as it's decoded showed a film a sixth
//  of a second ahead, then back, then on, all the time)
static void t_order(void) {
  static const struct { int sent, times, mute, how; } way[] = {
    {0, 1, 0, AVC_OWN}, {0, 0, 0, AVC_SHOWN}, {0, 2, 0, AVC_SHOWN}, {1, 1, 0, AVC_OWN}, {1, 0, 0, AVC_SENT},
    {0, 1, 1, AVC_UNSAID}, {0, 0, 1, AVC_UNSAID}, {1, 1, 1, AVC_UNSAID}, {1, 0, 1, AVC_UNSAID}};
  for (int m = 0; m < 9; m++) {
    hw_sent = way[m].sent; hw_times = way[m].times; hw_mute = way[m].mute;
    hw_unknown();
    char what[64];
    snprintf(what, sizeof what, "sent %d, times %d, mute %d", way[m].sent, way[m].times, way[m].mute);
    if (!open_it("a.mov", 30, 0)) return;
    CHECK(avc_as.how == way[m].how, "%s: taken for %d", what, avc_as.how);
    play(4);
    // (not told, and nothing said: found out from the first few pictures)
    int s = first_shot(0), found = way[m].mute && way[m].sent && !way[m].times ? 20 : 0;
    CHECK(s < 25 && shot[s].num == 0, "%s: picture %d first, after %d screens", what, shot[s].num, s);
    in_sync(s + 2 + found, nshot, what); smooth(s + 6 + found, nshot, 3, what);
    for (int n = 0; n < 6; n++) seek_and_look(rand_to(8000), 0.6, what);
    seek_and_look(2000, 0.6, what);
    int a = nshot;
    dec_us = 60000; play(2); dec_us = 7000; play(2); // (too slow for a while: some left out, and never back)
    CHECK(!look(a, nshot).back, "%s: too slow, it went back %d times", what, look(a, nshot).back);
    in_sync(nshot - 60, nshot, what); smooth(nshot - 60, nshot, 3, what);
    close_it();
  }
}
// (what it still holds when a key frame comes is lost: a skip lands on one, and a cut or a lot of movement
//  puts one in the middle. The pictures after it had each other's times)
static void t_key_drops(void) {
  static const struct { int sent, times, keeps, ends, clears; } way[] = {{0, 1, 0, 1, 1}, {0, 0, 0, 1, 1}, {1, 1, 2, 1, 1}, {1, 0, 2, 1, 1}, {1, 0, 1, 1, 1}, {1, 0, 4, 1, 1}, {1, 2, 3, 1, 1},
    {1, 0, 2, 2, 1}, {0, 0, 0, 2, 0}, {1, 0, 2, 1, 0}, {1, 0, 2, 0, 1}, {1, 1, 2, 0, 0}, {0, 0, 0, 0, 0}, {1, 0, 0, 0, 0}};
  for (int m = 0; m < 14; m++) {
    hw_ends = way[m].ends; hw_clears = way[m].clears;
    hw_sent = way[m].sent; hw_times = way[m].times; hw_keeps = way[m].keeps;
    for (hw_key_drops = 0; hw_key_drops < 2; hw_key_drops++) {
      hw_unknown();
      char what[64];
      snprintf(what, sizeof what, "sent %d, times %d, keeps %d, ends %d, clears %d, drops %d", hw_sent, hw_times, hw_keeps, hw_ends, hw_clears, hw_key_drops);
      if (!open_it("a.mov", 30, 0)) return;
      const int held = hw_sent ? hw_keeps > 0 : 1, over = !hw_key_drops;
      CHECK(avc_as.ends == (held ? hw_ends : avc_as.ends) && avc_as.over == (held && !hw_ends ? over : 1) && avc_as.gaps, "%s: taken for %s", what, lv_video_order());
      play(6);
      int s = first_shot(0);
      in_sync(s + 2, nshot, what);
      if (hw_ends || over || !held) smooth(s + 6, nshot, 6, what); // (else those it held are gone for good)
      CHECK(!look(s, nshot).back, "%s: it went back %d times", what, look(s, nshot).back);
      if (hw_ends || over || !held) for (int n = 0; n < 4; n++) seek_and_look(rand_to(8000), 0.6, what);
      else for (int n = 0; n < 4; n++) {
        const int b = nshot;
        lv_video_seek(V, rand_to(8000)); play(2.1);
        in_sync(nshot - 60, nshot, what); // (once it's there; back only for the skip itself)
        CHECK(look(b + 36, nshot).back == 0 && look(b + 36, nshot).skipped <= 6, "%s: %d skipped, %d back", what, look(b + 36, nshot).skipped, look(b + 36, nshot).back);
      }
      lv_video_seek(V, 1000); play(1);
      const int a = nshot;
      dec_us = 45000; play(1.5); dec_us = 7000; play(2); // (a stretch of hard pictures)
      CHECK(!look(a, nshot).back, "%s: a hard stretch, it went back %d times", what, look(a, nshot).back);
      in_sync(nshot - 60, nshot, what);
      close_it();
    }
  }
  hw_sent = hw_keeps = hw_key_drops = 0; hw_times = hw_ends = hw_clears = 1;
}
// (a picture still being written when it's said to be there: the frame shows an old one until it is)
static void t_written_late(void) {
  hw_writes_us = 6000;
  if (!open_it("a.mov", 30, 0)) return;
  play(3);
  CHECK(avc_slow > 50, "waited for %d pictures", avc_slow);
  int s = first_shot(0);
  in_sync(s + 2, nshot, "written late"); smooth(s + 6, nshot, 3, "written late");
  int a = nshot;
  dec_us = 30000; play(3); dec_us = 7000; // (hardly any ahead: each is shown the moment it's there)
  CHECK(!look(a, nshot).back && !look(a, nshot).none, "written late, few ahead: %d back", look(a, nshot).back);
  close_it();
  hw_ink_dry(1); hw_writes_us = 0; avc_slow = 0;
}
// (its last pictures come out too: a decoder keeps those that others could be shown before)
static void t_last_ones(void) {
  for (hw_sent = 0; hw_sent < 2; hw_sent++) {
    hw_keeps = hw_sent * 2; hw_unknown();
    if (!open_it("a.mov", 30, 0)) return;
    play(1);
    lv_video_seek(V, 10500);
    play(4);
    CHECK(lv_video_ended(V), "not at its end");
    CHECK(shot[nshot - 1].num == 359, "sent %d: the last one shown is %d", hw_sent, shot[nshot - 1].num);
    seek_and_look(3000, 0.6, "back from its end");
    close_it();
  }
  hw_sent = hw_keeps = 0;
}
// (its pictures without playing it: each once, in order, from where it's told, as fast as they're decoded, and small)
enum { SMALL_W = 208, SMALL_MOST = SMALL_W * SMALL_W * 4 };
static int took_small(LvVideo *v, uint8_t *rgba) { // (the one taken last: its number, and how high it is in *rgba)
  static uint8_t p[3][SMALL_MOST / 4];
  const int w = SMALL_W, h = SMALL_W * v->pic_h[v->pic_front] / v->pic_w[v->pic_front] & ~3;
  const LvSmall to = {p[0], p[1], p[2], w, h};
  int hd = -1, full = -1;
  if (lv_video_small(v, &to, &hd, &full) != 0) return -1;
  for (int k = 0; k < w * h; k++) {
    const double y = full ? p[0][k] : (p[0][k] - 16) * 255 / 219., z = full ? 1 : 255 / 224., U = (p[1][k] - 128) * z, V = (p[2][k] - 128) * z;
    const double c[3] = {y + (hd ? 1.5748 : 1.402) * V, y - (hd ? 0.1873 : 0.3441) * U - (hd ? 0.4681 : 0.7141) * V, y + (hd ? 1.8556 : 1.772) * U};
    for (int i = 0; i < 3; i++) rgba[k * 4 + i] = (uint8_t)fmin(255, fmax(0, c[i] + 0.5));
    rgba[k * 4 + 3] = 255;
  }
  const SceGxmTexture g = {.data = rgba, .fmt = SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, .stride = w * 4, .w = w, .h = h};
  return num_of(&g, w, h);
}
static void t_pictures(void) {
  static uint8_t cell[20][SMALL_MOST];
  // (from the hardware as NV12 and as RGB, and from the processor, however it keeps them; each: how long it is, and its next picture's number)
  static const struct { const char *name; int nv12, secs, on; } way[] = {{"a.mov", 3, 12, 1}, {"a.mov", 0, 12, 1}, {"vp9.mkv", 3, 12, 1}, {"r60.mov", 3, 8, 2}, {"v60.mkv", 3, 8, 2}, {"ten.mov", 3, 2, 1}, {"hevc.mp4", 3, 4, 1}, {"av1.webm", 3, 4, 1},
    {"mj.avi", 3, 4, 1}, {"deep.mkv", 3, 2, 1}, {"grey.mkv", 3, 2, 1}, {"rgb.mkv", 3, 2, 1}, {"whole.mkv", 3, 2, 1}, {"four.mkv", 3, 3, 2}};
  for (int m = 0; m < (int)(sizeof way / sizeof *way); m++) {
    if (access(media(way[m].name), F_OK) != 0) continue; // (this ffmpeg can't make it)
    hw_nv12 = way[m].nv12; hw_unknown(); fps = way[m].name[1] == '6' ? 60 : 30;
    const int room_then = room[1], main_then = room[3], opens_then = port_opens, soft = m > 1 && way[m].name[0] != 'a' && way[m].name[0] != 'r';
    if (!strcmp(way[m].name, "four.mkv")) { // (its decoder wants 55 MB: not when the app would be left with nothing)
      CHECK(!lv_video_open_pictures(media(way[m].name), NULL, NULL, NULL) && room[3] == main_then, "%s: opened with %d MB left", way[m].name, main_then >> 20);
      room[3] = 100 << 20;
    }
    LvVideo *v = lv_video_open_pictures(media(way[m].name), NULL, NULL, NULL);
    CHECK(v != NULL, "%s didn't open", way[m].name);
    if (!v) continue;
    CHECK(v->as < 0, "%s: it has a sound", way[m].name);
    if (v->hw == 0) CHECK(room[1] == room_then && !v->mem, "%s: it took the videos' memory, which one opened meanwhile needs", way[m].name);
    int64_t at = -1, t0 = vtime;
    int n = 0, last = -way[m].on, odd = 0, r = 0;
    while (n < 40 && (r = lv_video_next(v, 500, &at)) > 0) {
      const int num = took_small(v, cell[m]);
      odd += num != last + way[m].on || fabs((double)at - pic_ms(num)) > 2;
      last = num; n++;
    }
    CHECK(port_opens == opens_then, "%s: it took the sound port, which a video opened meanwhile needs", way[m].name);
    CHECK(n == 40 && !odd, "%s: %d pictures (%d), %d not in turn, the last %d", way[m].name, n, r, odd, last);
    if (!soft) CHECK(vtime - t0 < 900000, "%s: 40 pictures took %d ms", way[m].name, (int)((vtime - t0) / 1000));
    if (way[m].secs == 12) {
      lv_video_seek(v, 3000);
      r = lv_video_next(v, 2000, &at);
      CHECK(r == 1 && at >= 1960 && at <= 3040, "%s: from 3 s on (its key frame) came %d at %d", way[m].name, r, (int)at);
      lv_video_seek(v, 11500);
    }
    for (n = 0; n < 500 && (r = lv_video_next(v, 1000, &at)) > 0; n++) {}
    CHECK(r < 0 && n >= (way[m].secs < 12 ? 4 : 10) && (way[m].secs < 12 || n <= 61), "%s: at its end %d more, then %d", way[m].name, n, r);
    lv_video_close(v);
    sleep_us(150000);
    lv_video_pool_trim();
    CHECK(room[1] == room_then && !nthreads && !nconds, "%s: something's left of it", way[m].name);
    room[3] = main_then;
  }
  // (the same picture from the hardware's own colours and from RGB: alike)
  long off = 0; int px = 0;
  for (int k = 0; k < SMALL_W * 100; k++, px++) for (int c = 0; c < 3; c++) off += abs(cell[0][k * 4 + c] - cell[1][k * 4 + c]);
  CHECK(off / (px * 3) < 4, "its colours are %ld off", off / (px * 3));
  hw_nv12 = 3; hw_unknown(); fps = 30;
}
// (the row of frames over the bar, made beforehand (src/app/strips.c, as it is) and kept: one from the middle of each seventh,
//  also of one with a single key frame, and of one that's encrypted; stopped, or broken, nothing's kept)
static LvKeep STRIPS = {NULL, 8, 48ll << 20};
static int on_card(const char *path) { return access(path, F_OK) == 0; }
static int aside(void *(*what)(void *), void *arg, int kb) { (void)kb; what(arg); return 1; }
// (the picture coder's own tests are image_test.c's: its pixels, as they are)
uint8_t *lv_encode_jpeg(const LvPixels *p, int quality, size_t *n) { (void)quality; *n = (size_t)p->w * p->h * 4; uint8_t *b = malloc(*n); memcpy(b, p->rgba, *n); return b; }
int lv_decode(const uint8_t *data, size_t n, int max_w, int max_h, LvPixels *out) { if (n != (size_t)max_w * max_h * 4) return -1; *out = (LvPixels){malloc(n), max_w, max_h}; memcpy(out->rgba, data, n); return 0; }
#include "../../src/app/strips.c"
static int strip_num(const uint8_t *px, int k) { // (the number in the k-th of them: 13 bars, the outer ones cut a little)
  int num = 0;
  const float wide = 338.0f * VS_H / 180, off = (wide - VS_W) / 2;
  for (int b = 0; b < 13; b++) num |= (px[(VS_H / 2 * VS_ROW + k * VS_W + (int)((b + 0.5f) * wide / 13 - off)) * 4] > 128) << b;
  return num;
}
static void t_strips(void) {
  static const uint8_t key[32] = {7, 7, 7};
  static const struct { const char *name; int secs, rate, off; } way[] = {{"a.mov", 12, 30, 9}, {"longgop.mov", 12, 30, 15}, {"vp9.mkv", 12, 30, 15}, {"sixty.mov", 16, 60, 40}};
  char folder[600], path[700];
  snprintf(folder, sizeof folder, "%s/strips-%d", dir, (int)getpid());
  STRIPS.dir = folder;
  for (int m = 0; m < 4; m++) {
    volatile int stop = 0;
    const uint64_t name = 100 + m;
    const int room_then = room[1];
    unsigned have = 0;
    if (access(media(way[m].name), F_OK) != 0) continue;
    hw_unknown(); fps = way[m].rate;
    const int64_t t0 = vtime;
    int r = strip_make(media(way[m].name), name, m & 1 ? key : NULL, &stop);
    CHECK(r == 1 && vtime - t0 < 12000000, "%s: %d, in %d ms", way[m].name, r, (int)((vtime - t0) / 1000));
    uint8_t *px = strip_read(name, m & 1 ? key : NULL, &have);
    CHECK(px && have == VS_ALL, "%s: %x of its frames kept", way[m].name, have);
    for (int k = 0; px && k < VS_N; k++) {
      const int mid = way[m].secs * way[m].rate * (2 * k + 1) / (2 * VS_N), n = strip_num(px, k);
      CHECK(abs(n - mid) <= way[m].secs * way[m].rate / VS_N / 2 + 2, "%s: frame %d of the row is picture %d, not near %d", way[m].name, k, n, mid);
    }
    free(px);
    if (m & 1) { px = strip_read(name, NULL, &have); CHECK(!px, "%s: read without its key", way[m].name); free(px); }
const int64_t again = vtime;
    CHECK(strip_make(media(way[m].name), name, m & 1 ? key : NULL, &stop) == 1 && vtime - again < 1000, "%s: made again, though it's there", way[m].name);
    if (getenv("LV_SHOW")) printf("%s: its seven frames in %d ms\n", way[m].name, (int)((again - t0) / 1000));
    sleep_us(150000);
    lv_video_pool_trim();
    CHECK(room[1] == room_then && !nthreads && !nconds, "%s: something's left of it", way[m].name);
  }
  // (told to stop: nothing's kept, and said so; one that isn't there: that)
  volatile int stop = 1;
  CHECK(strip_make(media("a.mov"), 200, NULL, &stop) == -1, "it went on when told to stop");
  strip_path(200, path, sizeof path);
  CHECK(!on_card(path), "something's kept of one that was stopped");
  stop = 0;
  CHECK(strip_make(media("none.mov"), 201, NULL, &stop) == 0, "one that isn't there was made");
  // (what's written of one that plays, and read again)
  uint8_t *px = calloc((size_t)VS_ROW * VS_H, 4), *back;
  unsigned have = 0;
  px[5] = 77;
  strip_job(strip_write_main, 300, key, px, 5);
  back = strip_read(300, key, &have);
  CHECK(back && have == 5 && back[5] == 77, "what was written isn't what's read");
  free(back);
  strip_job(strip_read_main, 300, key, NULL, 0);
  strip_job(strip_read_main, 300, key, NULL, 0); // (the first of them taken by nobody)
  CHECK(strip_in && strip_in->have == 5, "not handed over");
  strip_over(strip_in); strip_in = NULL;
  char cmd[640]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", folder);
  CHECK(system(cmd) == 0, "its folder stays");
  fps = 30;
}
// (and while it's still coming: each as soon as it's there, from the hardware and the processor; at once let go of when
//  nobody wants them any more, however little of it has come)
static void t_pictures_no_chip(void) { // (a card's preview of one the hardware won't take: decoded without it, not given up)
  static uint8_t cell[SMALL_MOST];
  hw_gone = 1;
  LvVideo *v = lv_video_open_pictures(media("a.mov"), NULL, NULL, NULL);
  hw_gone = 0;
  CHECK(v != NULL, "it didn't open");
  if (!v) return;
  int n = 0, last = -1, odd = 0; int64_t at = 0;
  CHECK(!v->hw && !v->mem, "it isn't the software's, or it kept the videos' memory");
  while (n < 30 && lv_video_next(v, 500, &at) > 0) { const int num = took_small(v, cell); odd += num != last + 1; last = num; n++; }
  CHECK(n == 30 && !odd, "%d pictures, %d not in turn", n, odd);
  lv_video_close(v);
}
static void t_pictures_grow(void) {
  static uint8_t cell[SMALL_MOST];
  static const char *const name[] = {"a.mov", "vp9.mkv", "end.mov"};
  for (int m = 0; m < 3; m++) for (int early = 0; early < 2; early++) {
    grow_begin(name[m], 30, 12, early ? 0.02 : 3, 500);
    volatile int stop = early;
    lv_video_unwanted(1); // (said of a video that was to be watched, a while ago: nothing to do with this one)
    const int64_t t0 = vtime;
    LvVideo *v = lv_video_open_pictures(dl.from, NULL, &dl.g, &stop);
    int n = 0, last = -1, odd = 0, r = 0;
    int64_t at = 0;
    if (early) CHECK(!v, "%s: opened, though nobody wants it", name[m]);
    else {
      CHECK(v != NULL, "%s didn't open", name[m]);
      while (v && n < 200 && vtime - t0 < 20000000 && (r = lv_video_next(v, 100, &at)) >= 0) if (r) { const int num = took_small(v, cell); odd += num != last + 1; last = num; n++; }
      CHECK(n == 200 && !odd, "%s: %d pictures (%d), %d not in turn", name[m], n, r, odd);
      CHECK(vtime - t0 < 6500000, "%s: 200 pictures (6.7 s of it) at three times its speed took %d ms", name[m], (int)((vtime - t0) / 1000));
    }
    const int64_t t1 = vtime;
    stop = 1;
    if (v) lv_video_close(v);
    lv_video_unwanted(0);
    CHECK(!dl.g.stop && vtime - t1 < 200000 && (!early || vtime - t0 < 300000), "%s: let go of after %d ms", name[m], (int)((vtime - t1) / 1000));
    sleep_us(300000);
    CHECK(!dl.g.held && !lv_video_any(), "%s: still held", name[m]);
    grow_end();
  }
  lv_video_pool_trim();
}
// (from memory, without a file: no path, and its first bytes are all there ever is of it (media/heads.h). As many pictures as those
//  hold, in turn, and then it's over: nothing's waited for)
static struct { LvGrow g; uint8_t *b; } mem_now;
static int mem_read(LvGrow *g, int fd, int64_t pos, uint8_t *b, int n) {
  CHECK(fd < 0, "read through a file");
  if (pos >= g->have) return 0;
  if (n > g->have - pos) n = (int)(g->have - pos);
  memcpy(b, mem_now.b + pos, (size_t)n);
  return n;
}
static void mem_wait(LvGrow *g, int64_t pos, int ms) { sleep_us(ms * 1000); if (pos > g->have) g->failed = 1; }
// (what a decoder may take of the main memory: a preview's leaves the app the 40 MB below which it lets go of all it keeps ahead)
static void t_spare(void) {
  for (int preview = 0; preview < 2; preview++) {
    void *p[12];
    room[3] = 120 << 20;
    lv_big_spare(preview);
    for (int k = 0; k < 12; k++) CHECK((p[k] = lv_malloc(13u << 20)) != NULL, "no room in the heap either");
    CHECK(room[3] >= (preview ? 44 : 24) << 20 && room[3] < (preview ? 57 : 37) << 20, "%s: %d MB left", preview ? "a preview" : "a video", room[3] >> 20);
    for (int k = 0; k < 12; k++) lv_free(p[k]);
    CHECK(room[3] == 120 << 20, "not all given back");
  }
  lv_big_spare(0);
}
static void t_pictures_memory(void) {
  static uint8_t cell[SMALL_MOST];
  static const char *const name[] = {"a.mov", "vp9.mkv"};
  for (int m = 0; m < 2; m++) for (int part = 0; part < 2; part++) {
    size_t n;
    mem_now.b = lv_read_all(media(name[m]), NULL, &n);
    mem_now.g = (LvGrow){.whole = 1, .lead = -1, .later = -1, .total = (int64_t)n, .have = part ? (int64_t)n / 3 : (int64_t)n, .done = !part, .failed = part, .read = mem_read, .wait = mem_wait, .wake = dl_wake, .jump = dl_jump, .reach = dl_reach, .here = dl_here};
    volatile int stop = 0;
    const int64_t t0 = vtime;
    LvVideo *v = lv_video_open_pictures("", NULL, &mem_now.g, &stop);
    CHECK(v != NULL, "%s didn't open from memory", name[m]);
    int k = 0, last = -1, odd = 0, r = 0;
    int64_t at = 0;
    while (v && k < 400 && vtime - t0 < 20000000 && (r = lv_video_next(v, 100, &at)) >= 0) if (r) { const int num = took_small(v, cell); odd += num != last + 1; last = num; k++; }
    if (part) CHECK(k > 24 && k < 300 && r < 0 && odd <= 2, "%s: %d pictures of a third (%d), %d not in turn", name[m], k, r, odd);
    else CHECK(k >= 350 && !odd, "%s: %d pictures (%d), %d not in turn", name[m], k, r, odd);
    if (v) lv_video_close(v);
    sleep_us(300000);
    CHECK(!mem_now.g.held && !lv_video_any(), "%s: still held", name[m]);
    free(mem_now.b);
  }
  lv_video_pool_trim();
}
static void t_many_refs(void) { // (its pictures look back at up to nine: the hardware's told, and has the memory)
  if (!open_it("refs9.mov", 30, 0)) return;
  CHECK(hw.refs == 9, "the hardware was told %d", hw.refs);
  play(3);
  int s = first_shot(0);
  in_sync(s + 2, nshot, "nine to look back at"); smooth(s + 6, nshot, 3, "nine to look back at");
  close_it();
}
// (the real one keeps five pictures of 1280 x 720 at most, by what others found. One that needs more is the processor's
//  where that's quick enough, and goes twice as fast there; a bigger one's the system player's, at once and with nothing of
//  ours left behind; and the next video's ours again)
static void t_too_many_refs(void) {
  hw_most_refs = 5; sys_takes = 1;
  int64_t t = vtime;
  if (!open_it("refs9.mov", 30, 0)) return;
  CHECK(V->sw && !V->hw && vtime - t < 450000, "nine to look back at, more than it keeps: %s, after %d ms", !V->sw ? "the system's" : V->hw ? "in the hardware" : "ours", (int)((vtime - t) / 1000));
  CHECK(!hw.lib && !hw.c, "the H.264 hardware kept");
  play(2);
  in_sync(first_shot(0) + 2, nshot, "in software");
  lv_video_set_speed(V, 200);
  CHECK(lv_video_speed(V) == 200, "doesn't go twice as fast");
  play(1);
  close_it();
  hw_most_refs = 4;
  t = vtime; room_was = room[1];
  V = lv_video_open(media("low.mov"), NULL, 0);
  CHECK(V && !V->sw && vtime - t < 450000, "720p, and more to look back at than it keeps: %s, after %d ms", V ? "ours" : "not opened", (int)((vtime - t) / 1000));
  CHECK(!hw.lib && !hw.c && room[1] == room_was, "the H.264 hardware, or its memory, kept from the system player");
  if (V) close_it();
  hw_most_refs = 5;
  sys_takes = 0;
  if (!open_it("a.mov", 30, 0)) return;
  play(2);
  CHECK(V->hw, "the next one isn't in the hardware");
  in_sync(first_shot(0) + 2, nshot, "after one it turned down");
  close_it();
  hw_most_refs = 16;
}
// (the one before takes its time to stop, its decoder at a picture for more than a second: whoever closed it has gone on by then,
//  and the next one, opened at once, is ours all the same, in the hardware, and goes twice as fast. It was the system's,
//  beside one that still had the hardware)
static void t_still_closing(void) {
  sys_takes = 1;
  for (int k = 0; k < 3; k++) {
    if (!open_it("a.mov", 30, 0)) return;
    play(1.2);
    dec_us = k == 1 ? 4500000 : 1300000;
    play(0.3);
    lv_video_close(V); V = NULL;
    CHECK(nlate == 1, "closed within 0.4 s, its decoder at a picture");
    dec_us = 7000;
    if (!open_it(k ? "low.mov" : "end.mov", k ? 24 : 30, 0)) return;
    CHECK(V->sw && V->hw && !nlate, "opened as the one before was closing: %s", !V->sw ? "in the system's player" : "not in the hardware");
    play(1);
    lv_video_set_speed(V, 200);
    play(1.5);
    CHECK(lv_video_speed(V) == 200 && lv_video_pos(V) > 3000, "not twice as fast: at %d ms", (int)lv_video_pos(V));
    close_it();
  }
  sys_takes = 0;
}
// (no memory for the first one of a run, or the hardware in some state that passes: what it can do hasn't been found out then, and
//  isn't taken to be. The next one's as ever)
static void t_unlucky_first(void) {
  sys_takes = 0;
  for (int k = 0; k < 2; k++) {
    int was[4];
    memcpy(was, room, sizeof was);
    hw_unknown(); lv_video_pool_trim();
    if (k) hw_most_refs = 2; else room[1] = room[2] = 0;
    V = lv_video_open(media("low.mov"), NULL, 0);
    if (V) { CHECK(!V->hw, "in hardware that isn't there"); play(0.5); close_it(); }
    hw_most_refs = 16;
    sleep_us(200000); lv_video_pool_trim();
    memcpy(room, was, sizeof was);
    if (!open_it("a.mov", 30, 0)) return;
    CHECK(V->hw && V->chip->nv12 && V->chip->known, "after one there was %s for: %s", k ? "no decoder" : "no memory", !V->hw ? "not in the hardware" : "RGBA");
    play(2);
    in_sync(first_shot(0) + 2, nshot, "after an unlucky one"); smooth(first_shot(0) + 6, nshot, 3, "after an unlucky one");
    close_it();
  }
}
static void t_not_for_the_hardware(void) { // (ten bits a colour: known at once, not found out after ten seconds of nothing, and played in software)
  int64_t t = vtime;
  if (!open_it("ten.mov", 30, 0)) return;
  CHECK(V->sw && !V->hw && !hw.lib && vtime - t < 500000, "ten bits a colour: %s, after %d ms", V->hw ? "in the hardware" : V->sw ? "in software" : "the system's", (int)((vtime - t) / 1000));
  play(2.5);
  in_sync(first_shot(0) + 2, 100, "ten bits a colour"); smooth(first_shot(0) + 6, 100, 3, "ten bits a colour");
  close_it();
}
// ---- big pictures, and sixty of them a second ----
// (1080p, wide and upright: by the ways the system's own programs have into the hardware, where one of them does it)
static void t_big(void) {
  static const struct { const char *name; double fps; int does, way; } m[] = {{"wide.mov", 30, 3, 1}, {"wide.mov", 30, 2, 2}, {"up.mov", 30, 3, 1}, {"up720.mov", 30, 0, 0}, {"wide60.mov", 60, 1, 1}};
  for (int k = 0; k < 5; k++) {
    hw_unknown(); hw_big = m[k].does;
    if (!open_it(m[k].name, m[k].fps, 0)) return;
    CHECK(V->hw && V->avc.way == m[k].way && V->npic >= 8, "%s (%d): %s, way %d, %d frames", m[k].name, m[k].does, V->hw ? "in the hardware" : "not in the hardware", V->avc.way, V->npic);
    play(2);
    int s = first_shot(0);
    CHECK(shot[s].num == 0 && s < 25, "%s: picture %d first, after %d screens", m[k].name, shot[s].num, s);
    in_sync(s + 2, nshot, m[k].name); smooth(s + 6, nshot, m[k].fps > 30 ? 6 : 3, m[k].name);
    int a = nshot;
    lv_video_seek(V, 500); play(1.5);
    CHECK(!look(a + 30, nshot).back && abs(shot[nshot - 1].num - (int)(1.9 * m[k].fps)) < m[k].fps / 4, "%s: on picture %d 1.5 s after a seek to 0.5", m[k].name, shot[nshot - 1].num);
    close_it();
  }
  // (none of the ways does it: in software, and never by the system's player, which takes it and shows nothing)
  hw_unknown(); hw_big = 0; sys_takes = 1;
  int64_t t = vtime;
  if (!open_it("wide.mov", 30, 0)) return;
  CHECK(V->sw && !V->hw && vtime - t < 600000, "1080p, and none of the ways does it: %s, after %d ms", V->sw ? "ours" : "the system's", (int)((vtime - t) / 1000));
  CHECK(!hw.lib && !hw.c, "the H.264 hardware kept");
  play(3); smooth(first_shot(0) + 6, nshot, 3, "1080p in software");
  close_it();
  // (nor where it's set to be the one that plays)
  lv_video_sys_only = 1;
  for (int k = 0; k < 2; k++) {
    if (!open_it(k ? "ten.mov" : "wide.mov", 30, 0)) return;
    CHECK(V->sw && !V->hw, "%s with the system's player set: %s", k ? "ten bits" : "1080p", V->sw ? "in the hardware" : "the system's");
    close_it();
  }
  lv_video_sys_only = 0;
  hw_big = 3; sys_takes = 0;
}
// (hardware that takes nothing higher than it's wide screens are: a tall clip that fits in what 1080p takes is played as one
//  of those, and a taller one in software. Never by the system's player, which stutters with them; and both go round, and faster)
static void t_tall(void) {
  static const struct { const char *name; int hw, way; } m[] = {{"up1056.mov", 1, 1}, {"up720.mov", 0, 0}};
  for (int k = 0; k < 2; k++) {
    hw_unknown(); hw_big = 3; hw_rows = 1; sys_takes = 1;
    if (!open_it(m[k].name, 30, 1)) return;
    CHECK(V->sw && !!V->hw == m[k].hw && (!V->hw || V->avc.way == m[k].way), "%s: %s, way %d", m[k].name, !V->sw ? "the system's" : V->hw ? "in the hardware" : "in software", V->avc.way);
    play(10);
    in_sync(first_shot(0) + 2, first_shot(0) + 90, m[k].name); smooth(first_shot(0) + 6, first_shot(0) + 230, 4, m[k].name);
    CHECK(look(first_shot(0) + 6, nshot).back == 2, "%s: ten seconds of four: round twice", m[k].name);
    lv_video_set_speed(V, 200);
    CHECK(lv_video_speed(V) == 200, "%s doesn't go faster", m[k].name);
    close_it();
  }
  hw_rows = 0; sys_takes = 0;
}
// (the system's player, set to be the one that plays: it doesn't go round by itself, told to or not)
static void t_sys_round(void) {
  lv_video_sys_only = 1; sys_takes = 1;
  if (!open_it("clip.mov", 30, 1)) return;
  CHECK(!V->sw, "not the system's");
  int rounds = 0, was = 0;
  for (int k = 0; k < 110; k++) { play(0.1); const int at = (int)lv_video_pos(V); rounds += at + 1000 < was; was = at; }
  CHECK(rounds >= 3 && rounds <= 5, "11 s of a clip of two: %d times round", rounds);
  close_it();
  lv_video_sys_only = 0; sys_takes = 0;
}
// (a big one's decoder needs more video memory than there is: the app's asked to let go of some)
static void t_big_room(void) {
  room[1] = 14 << 20; room_gives = 30 << 20;
  if (!open_it("wide.mov", 30, 0)) return;
  CHECK(V->hw && room_asked, "1080p with 14 MB of video memory: %s, asked for more %d times", V->hw ? "in the hardware" : "not in the hardware", room_asked);
  play(2); smooth(first_shot(0) + 6, nshot, 3, "1080p with 14 MB of video memory");
  close_it();
}
// (what's noted on the card of the ways that are new: one that took the app down isn't tried again, until it's asked for)
static void t_noted(void) {
  static char at[300];
  snprintf(at, sizeof at, "/tmp/player-note-%d", (int)getpid());
  lv_video_notes = at;
  static const struct { const char *was; int way; const char *is; } m[] = {{NULL, 1, "-+----"}, {"-+----", 1, "-+----"}, {"-?----", 2, "-x+---"}, {"-x?---", 9, NULL}, {"-x", 1, "-+----"}, {"-+?-xx", 1, "-+?-xx"}};
  for (int k = 0; k < 6; k++) {
    remove(at);
    if (m[k].was) { FILE *f = fopen(at, "w"); fputs(m[k].was, f); fclose(f); }
    hw_unknown();
    memset(hw_tried, 0, sizeof hw_tried);
    room_was = room[1];
    V = lv_video_open(media("wide.mov"), NULL, 0);
    CHECK(V && V->sw && (m[k].way == 9 ? !V->hw : V->hw && V->avc.way == m[k].way), "noted %s: %s, way %d", m[k].was ? m[k].was : "nothing", !V ? "not opened" : V->hw ? "in the hardware" : V->sw ? "in software" : "the system's", V && V->hw ? V->avc.way : -1);
    CHECK(m[k].way < 9 || !(hw_tried[1] | hw_tried[2]), "one that took the app down was tried again");
    char is[16] = "";
    FILE *f = fopen(at, "r"); if (f) { if (!fgets(is, sizeof is, f)) is[0] = 0; fclose(f); }
    if (m[k].is && strcmp(is, m[k].is)) fail("noted %s, then %s, not %s", m[k].was ? m[k].was : "nothing", is, m[k].is);
    if (V) { play(0.5); close_it(); }
  }
  // (both down: asked for again in Settings, they're tried again)
  sys_takes = 0;
  { FILE *f = fopen(at, "w"); fputs("-xx---", f); fclose(f); }
  hw_unknown(); lv_video_retry();
  if (open_it("wide.mov", 30, 0)) { CHECK(V->hw && V->avc.way == 1, "tried again when it's asked for: way %d", V->avc.way); play(0.5); close_it(); }
  // (a card that can't be written: nothing new is tried without a note of it)
  hw_unknown(); lv_video_notes = "/nowhere/at/all"; memset(hw_tried, 0, sizeof hw_tried);
  V = lv_video_open(media("wide.mov"), NULL, 0);
  CHECK(V && !V->hw && !hw_tried[1], "tried with no note of it on the card");
  if (V) close_it();
  remove(at); lv_video_notes = NULL;
}
// (1080p of sixty a second says level 4.2, more than some hardware takes: then it's said to be 4.1. And where only what the file
//  says will do, that)
static void t_level(void) {
  static const int does[] = {41, 0, -42};
  for (int k = 0; k < 3; k++) {
    hw_unknown(); hw_level = does[k]; dec_us = 9000;
    if (!open_it("wide60.mov", 60, 0)) return;
    play(2);
    CHECK(V->hw && !lv_video_failed(V), "level 4.2 on a chip of %d: %s", does[k], V->hw ? "given up on" : "not in the hardware");
    int s = first_shot(0);
    CHECK(shot[s].num <= 2 && s < 25, "level 4.2 on a chip of %d: picture %d first, after %d screens", does[k], shot[s].num, s);
    in_sync(s + 6, nshot, "level 4.2");
    close_it();
  }
  hw_level = 0; dec_us = 7000;
}
// (720p that says level 2.1, as some sites' trailers do, on a chip that goes by it: said to be what it needs)
static void t_level_low(void) {
  hw_unknown(); hw_strict = 31;
  if (open_it("low.mov", 24, 0)) {
    play(3);
    CHECK(V->hw && !lv_video_failed(V) && V->has_frame, "720p of level 2.1: %s", V->hw ? "no picture" : "not in the hardware");
    close_it();
  }
  hw_strict = 0;
}
// (the system's player takes it and never shows a thing: given up on, not waited for without an end)
static void t_sys_dumb(void) {
  sys_takes = sys_dumb = 1; room_was = room[1]; nshot = nheard = 0;
  V = lv_video_open_as(media("a.mov"), NULL, NULL, 0, 1);
  CHECK(V && !V->sw, "not in the system's player");
  if (V) {
    int k = 0;
    while (k < 20 && !lv_video_failed(V)) { play(1); k++; }
    CHECK(k >= 8 && k < 15, "nothing shown for %d s: %s", k, k < 20 ? "given up on" : "still waiting");
    close_it();
  }
  sys_takes = sys_dumb = 0;
}
// (its own buffer full for a moment: the packet's sent again, and no picture's lost)
static void t_full_for_now(void) {
  hw_fulls = 7;
  if (!open_it("a.mov", 30, 0)) return;
  play(4);
  int s = first_shot(0);
  in_sync(s + 2, nshot, "full for a moment"); smooth(s + 6, nshot, 3, "full for a moment");
  close_it();
  hw_fulls = 0;
}
// (sixty a second, and a picture takes the hardware longer than a screen lasts: every other one, evenly, and none backward.
//  Where the time's enough, all of them. And the next such video starts the way this one ended)
static void t_sixty(void) {
  static const int us[] = {12000, 15000, 17500, 19000, 24000, 29000};
  for (int k = 0; k < 6; k++) for (int again = 0; again < 2; again++) {
    if (!again) hw_unknown();
    dec_us = dec_key_us = us[k];
    if (!open_it("sixty.mov", 60, 0)) return;
    play(10);
    int a = first_shot(0) + (again ? 40 : 150), all = us[k] < 16000, odd = 0, back = 0, gap = 0, n = 0, run = 0;
    for (int s = a + 1; s < nshot; s++) {
      if (shot[s].num == shot[s - 1].num) { run++; continue; }
      const int by = shot[s].num - shot[s - 1].num;
      n++; back += by < 0;
      if (by > gap) gap = by;
      if (n > 1 && run + 1 != (all ? 1 : 2)) odd++;
      run = 0;
    }
    const double per = n / ((nshot - a) / 59.94);
    char what[80]; snprintf(what, sizeof what, "sixty a second at %d us each%s", us[k], again ? ", once more" : "");
    if (getenv("LV_SHOW")) printf("%s: %.1f a second, %d of %d odd, %d back, at most %d on\n", what, per, odd, n, back, gap);
    CHECK(!back && gap <= (all ? 2 : 4) && odd <= (all ? 6 : n / 25) && per > (all ? 58.5 : 29) && per < (all ? 61 : 31), "%s: %.1f shown a second, %d of %d not as long as the others, %d back, %d on at most", what, per, odd, n, back, gap);
    in_sync(a, nshot, what);
    // (a seek: as even after it)
    int b = nshot;
    lv_video_seek(V, 2000); play(4);
    Look l = look(b + 60, nshot);
    CHECK(!l.back, "%s: %d back after a seek", what, l.back);
    in_sync(b + 60, nshot, what);
    sound_whole(first_heard(nheard - 100), what);
    close_it();
  }
  dec_us = 7000; dec_key_us = 15000;
}
// (closed while its reader waits on the memory card for five seconds: the next one plays at once, in the
//  hardware, and all of the first is let go of once the card answers. It kept the hardware and all its
//  memory for good, and every video after it went to the system's player)
static void t_stuck_reader(void) {
  static const char *const next[] = {"a.mov", "vp9.mkv", "clip.mov"};
  for (int m = 0; m < 3; m++) {
    if (!open_it("a.mov", 30, 0)) return;
    play(2);
    card_stops = 5000000;
    lv_video_seek(V, 9000);
    sleep_us(100000);
    int64_t t = vtime;
    lv_video_close(V);
    CHECK(vtime - t < 600000, "closing took %d ms", (int)((vtime - t) / 1000));
    memset(was, 0, sizeof was);
    if (!open_it(next[m], 30, 0)) return;
    CHECK(vtime - t < 900000, "the next opened after %d ms", (int)((vtime - t) / 1000));
    CHECK(m == 1 || V->hw, "%s isn't in the hardware", next[m]);
    CHECK(nthreads == 4, "%d threads: the stuck one's gone, or more are", nthreads);
    play(1.5);
    int s = first_shot(0);
    in_sync(s + 2, nshot, "after a stuck one"); smooth(s + 6, nshot, 3, "after a stuck one");
    sound_whole(first_heard(0), "after a stuck one");
    play(4);
    CHECK(lv_video_reap() == 0, "the stuck one's still there");
    close_it();
  }
}
static void t_sound_port_busy(void) { // (the player before lets go of its sound a moment later: this one has sound all the same)
  port_busy_until = vtime + 300000;
  if (!open_it("a.mov", 30, 0)) return;
  play(3);
  CHECK(port_kind == SCE_AUDIO_OUT_PORT_TYPE_MAIN, "it plays through another port");
  sound_whole(first_heard(0), "a port that was busy");
  int s = first_shot(0);
  in_sync(s + 30, nshot, "a port that was busy");
  close_it();
  port_busy_until = INT64_MAX; // (never free: through the music's)
  if (!open_it("a.mov", 30, 0)) return;
  play(3);
  CHECK(port_kind == SCE_AUDIO_OUT_PORT_TYPE_BGM && first_heard(0) < nheard, "no sound");
  close_it();
}
static void t_nearly_too_slow(void) { // (a picture takes 36 ms to decode, 26 with its edges not smoothed, and 33 are there for it: left unsmoothed now and then, none comes late)
  soft_us = 36000; nolf_as = 0.72;
  if (!open_it("vp9.mkv", 30, 0)) return;
  play(12);
  int s = first_shot(0);
  smooth(s + 6, s + 660, 4, "nearly too slow");
  in_sync(s + 2, s + 660, "nearly too slow");
  close_it();
}

// ---- playing while it downloads ----
static void t_grow_fast(void) { // (it comes twice as fast as it plays: never waits)
  if (!grow_it("a.mov", 30, 12, 2, 200000, 0)) return;
  play(13.5);
  int s = first_shot(0);
  CHECK(s < 70, "started after %d screens", s);
  smooth(s, s + 690, 4, "a quick download"); in_sync(s + 2, s + 690, "a quick download");
  sound_whole(first_heard(0), "a quick download");
  CHECK(!waits_from(s + 10, NULL), "it waited %d times", waits_from(s + 10, NULL));
  CHECK(lv_video_ended(V), "hasn't ended");
  grow_end();
}
static void t_grow_slow(void) { // (at 6 tenths of its speed: it waits, mostly before it starts, and plays whole after)
  if (!grow_it("a.mov", 30, 12, 0.6, 200000, 0)) return;
  play(26);
  int s = first_shot(0), all, n;
  n = waits_from(s + 10, &all);
  if (getenv("LV_SHOW")) printf("%s: started after %d screens, waited %d times, %d screens in all\n", test, s, n, all);
  CHECK(n <= 1 && all + s < 60 * 10, "it waited %d times, %d screens in all", n, all);
  CHECK(lv_video_ended(V) && shot[nshot - 1].num > 355, "ended on picture %d", shot[nshot - 1].num);
  int back = 0, skipped = 0;
  for (int k = s + 1; k < nshot; k++) { back += shot[k].num < shot[k - 1].num; if (shot[k].num > shot[k - 1].num + 1) skipped++; }
  CHECK(!back && skipped <= n, "%d backward, %d skipped", back, skipped);
  in_sync(s + 2, nshot, "a slow download");
  grow_end();
}
static void t_grow_stops(void) { // (nothing comes for five seconds: held, and on by itself)
  dl.stop_at = 2; dl.stop_for = 5;
  if (!grow_it("a.mov", 30, 12, 1.5, 200000, 0)) return;
  play(20);
  int s = first_shot(0), all, n = waits_from(s + 10, &all);
  if (getenv("LV_SHOW")) printf("%s: started after %d screens, waited %d times, %d screens in all\n", test, s, n, all);
  CHECK(n == 1, "it waited %d times (%d screens)", n, all);
  CHECK(lv_video_ended(V), "hasn't ended");
  in_sync(s + 2, nshot, "a download that stopped");
  grow_end();
}
static void t_grow_fails(void) { // (it breaks off for good: what's there is played, and it ends)
  dl.fail_at = 4;
  if (!grow_it("a.mov", 30, 12, 1.2, 200000, 0)) return;
  play(12);
  int s = first_shot(0);
  CHECK(lv_video_ended(V), "hasn't ended");
  CHECK(shot[nshot - 1].num > 110 && shot[nshot - 1].num < 160, "ended on picture %d", shot[nshot - 1].num);
  smooth(s, s + 200, 4, "a download that failed");
  grow_end();
}
static void t_grow_again(void) { // (it breaks off, and whoever shows it asks for it again: it waits where it ran out, and goes on from there)
  dl.fail_at = 4; dl.back_at = 12;
  dl.g.again = 1;
  if (!grow_it("a.mov", 30, 12, 1.2, 200000, 0)) return;
  play(9);
  CHECK(lv_video_buffering(V) && !lv_video_ended(V), "it doesn't wait: at %lld", (long long)lv_video_pos(V));
  const int64_t at = (int64_t)lv_video_pos(V);
  play(16);
  int s = first_shot(0), all, n = waits_from(s + 10, &all), back = 0;
  if (getenv("LV_SHOW")) printf("%s: waited at %lld ms, %d times, %d screens in all\n", test, (long long)at, n, all);
  CHECK(at > 3500 && at < 5500, "it waits at %lld", (long long)at);
  CHECK(n == 1, "it waited %d times (%d screens)", n, all);
  for (int k = s + 1; k < nshot; k++) back += shot[k].num < shot[k - 1].num;
  CHECK(!back && lv_video_ended(V) && shot[nshot - 1].num > 355, "%d backward, ended on picture %d", back, shot[nshot - 1].num);
  in_sync(s + 2, nshot, "a download that broke off and went on");
  grow_end();
}
static int nearest_key(const char *name, int ms) { // (the key frame nearest to there, ms)
  AVFormatContext *f = NULL;
  int best = -1;
  if (avformat_open_input(&f, media(name), NULL, NULL) < 0) return -1;
  for (unsigned s = 0; s < f->nb_streams; s++) {
    AVStream *st = f->streams[s];
    if (st->codecpar->codec_type != AVMEDIA_TYPE_VIDEO) continue;
    for (int k = 0; k < avformat_index_get_entries_count(st); k++) {
      const AVIndexEntry *e = avformat_index_get_entry(st, k);
      const int at = (int)av_rescale_q(e->timestamp - avformat_index_get_entry(st, 0)->timestamp, st->time_base, (AVRational){1, 1000}); // (the first is shown at 0)
      if ((e->flags & AVINDEX_KEYFRAME) && (best < 0 || abs(at - ms) < abs(best - ms))) best = at;
    }
  }
  avformat_close_input(&f);
  return best;
}
static void t_grow_seek(void) { // (gone to where nothing's here yet: it's fetched from there, and plays; back again, at once)
  dl.asks = 0.3;
  if (!grow_it("a.mov", 30, 12, 1.5, 200000, 0)) return;
  play(1);
  CHECK(lv_video_anywhere(V), "it can only go to what's here");
  const int key = nearest_key("a.mov", 9000);
  int a = nshot;
  lv_video_seek(V, 9000);
  play(0.1);
  CHECK(lv_video_buffering(V) && abs((int)lv_video_pos(V) - key) < 5, "a seek past the download: at %d ms, the key frame nearest at %d", (int)lv_video_pos(V), key);
  play(3);
  int k = a;
  while (k < nshot && !(pic_ms(shot[k].num) >= key - 40 && !shot[k].buf)) k++;
  if (getenv("LV_SHOW")) printf("%s: there after %d screens, on picture %d\n", test, k - a, k < nshot ? shot[k].num : -1);
  CHECK(k - a < 90, "a seek past the download came after %d screens", k - a);
  in_sync(k + 5, nshot, "a seek past the download");
  smooth(k + 5, nshot, 3, "a seek past the download");
  // (back to what was here before: at once, and exactly there)
  a = nshot;
  lv_video_seek(V, 500);
  play(1);
  k = a;
  while (k < nshot && !(shot[k].num >= 13 && shot[k].num < 20)) k++;
  CHECK(k - a < 45, "a seek back came after %d screens", k - a);
  in_sync(nshot - 20, nshot, "a seek back");
  // (what was left out comes too, and it plays on to its end)
  play(13);
  CHECK(dl.g.done && lv_video_ended(V), "not all of it came, or it hasn't ended");
  int32_t ms[8][2];
  CHECK(lv_video_parts(V, ms, 8) == 0, "all of it is here, and it says otherwise");
  grow_end();
  // (the site only sends it whole: gone to where it isn't, it's waited for; another seek meanwhile is done at once)
  dl.whole = 1;
  if (!grow_it("a.mov", 30, 12, 1.5, 200000, 0)) return;
  play(1);
  CHECK(lv_video_anywhere(V) && lv_video_in_turn(V, 9000) && !lv_video_in_turn(V, 500), "not anywhere, or not in its turn");
  int n = lv_video_parts(V, ms, 8);
  CHECK(n == 1 && ms[0][0] == 0 && ms[0][1] > 1500 && ms[0][1] < 3500, "%d pieces, the first %d to %d ms", n, (int)ms[0][0], (int)ms[0][1]);
  lv_video_seek(V, 9000);
  play(1);
  CHECK(lv_video_buffering(V), "a seek past what it sends: at %d ms", (int)lv_video_pos(V));
  const int near = lv_video_waits(V);
  play(1);
  CHECK(near > 15 && near < 60 && lv_video_waits(V) > near, "how near that is: %d, %d", near, lv_video_waits(V));
  a = nshot;
  lv_video_seek(V, 500);
  play(1.5);
  k = a;
  while (k < nshot && !(shot[k].num >= 13 && shot[k].num < 20)) k++;
  CHECK(k - a < 45, "a seek back came after %d screens", k - a);
  in_sync(nshot - 20, nshot, "a seek back");
  grow_end();
}
static void t_grow_pieces(void) { // (sent in pieces, hls.h: how long it is is known from the start, and it's gone to by the piece, nothing looked for on the way)
  dl.pieces = 1; dl.asks = 0.3;
  if (!grow_it("pieces.ts", 30, 12, 1.5, 200000, 0)) return;
  CHECK(lv_video_duration(V) == 12000 && lv_video_anywhere(V), "it's %d ms long", (int)lv_video_duration(V));
  play(3.5);
  int s = first_shot(0);
  CHECK(s < 60, "its first picture after %d screens", s);
  smooth(s + 2, nshot, 3, "in pieces"); beeps_in(s, 3, "in pieces");
  // (far past what's here: that piece comes first, and there it goes on, at the very moment, not at the piece's beginning)
  dl.jumps = 0;
  int a = nshot;
  lv_video_seek(V, 9100);
  play(3);
  int k = a;
  while (k < nshot && !(pic_ms(shot[k].num) >= 7960 && !shot[k].buf)) k++;
  if (getenv("LV_SHOW")) printf("%s: there after %d screens, on picture %d, gone elsewhere %d times\n", test, k - a, k < nshot ? shot[k].num : -1, dl.jumps);
  CHECK(k - a < 90 && dl.jumps <= 2, "a seek past the download came after %d screens, gone elsewhere %d times", k - a, dl.jumps);
  smooth(k + 5, nshot, 3, "a seek in pieces");
  // (and back to what's here: at once, and to the picture)
  a = nshot;
  lv_video_seek(V, 1500);
  play(1.4);
  for (k = a; k < nshot && !(shot[k].num >= 43 && shot[k].num < 50); k++) {}
  CHECK(k - a < 45, "a seek back came after %d screens", k - a);
  smooth(k + 5, nshot, 3, "back in pieces");
  play(12);
  CHECK(dl.g.done && lv_video_ended(V) && shot[nshot - 1].num == 359, "it hasn't ended, or not with its last picture: %d", shot[nshot - 1].num);
  grow_end();
  dl.pieces = 1;
  if (!grow_it("pieces.ts", 30, 12, 6, 0, 1)) return; // (over and over)
  play(26);
  CHECK(!lv_video_ended(V), "it looped, and ended");
  beeps_in(first_shot(0), 20, "in pieces, over and over");
  grow_end();
}
static void t_grow_scrub(void) { // (the bar dragged over what isn't here yet: nothing's fetched for it, the picture stands; let go there, it is)
  dl.asks = 0.2;
  if (!grow_it("a.mov", 30, 12, 1.2, 200000, 0)) return;
  play(2);
  const int jumps = dl.jumps;
  int a = nshot;
  for (int k = 0; k < 60; k++) { lv_video_scrub(V, 6000 + k * 60); screen_goes_by(); }
  CHECK(dl.jumps == jumps, "%d parts fetched while the bar was dragged", dl.jumps - jumps);
  CHECK(shot[nshot - 1].num == shot[a + 10].num, "it played on while the bar was dragged: %d to %d", shot[a + 10].num, shot[nshot - 1].num);
  a = nshot;
  for (int k = 0; k < 40; k++) { lv_video_scrub(V, 1500 - k * 20); screen_goes_by(); }
  CHECK(shot[nshot - 1].num != shot[a].num && pic_ms(shot[nshot - 1].num) < 1600, "over what's here it shows picture %d", shot[nshot - 1].num);
  a = nshot;
  lv_video_seek(V, 8000);
  play(3);
  CHECK(dl.jumps == jumps + 1 && !lv_video_buffering(V) && lv_video_pos(V) > 7000, "let go: %d fetched, at %d ms", dl.jumps - jumps, (int)lv_video_pos(V));
  in_sync(nshot - 60, nshot, "let go past the download");
  grow_end();
}
static void t_grow_index_last(void) { // (its index at its end: fetched from there first, it plays while the rest comes)
  dl.asks = 0.3;
  if (!grow_it("end.mov", 30, 12, 1.5, 200000, 0)) return;
  int64_t t = vtime;
  play(4);
  int s = first_shot(0);
  if (getenv("LV_SHOW")) printf("%s: started after %d screens, %d jumps\n", test, s, dl.jumps);
  CHECK(s < 110, "started after %d screens", s);
  in_sync(s + 2, nshot, "index fetched first"); smooth(s, nshot, 4, "index fetched first");
  play(10);
  CHECK(lv_video_ended(V), "hasn't ended");
  CHECK(dl.jumps == 2, "%d jumps", dl.jumps);
  grow_end();
  // (the site only sends it whole: opened once it's all here)
  dl.whole = 1;
  t = vtime;
  if (!grow_it("end.mov", 30, 12, 4, 200000, 0)) return;
  CHECK(vtime - t > 2800000, "opened before its index was there");
  play(2);
  in_sync(first_shot(0) + 2, nshot, "index with the rest");
  grow_end();
}
static void t_grow_webm(void) { // (nothing there yet when it's opened; an index only at its end, and its times in no table)
  static const char *const names[] = {"beeps.webm", "vp9.mkv", "vp9.mkv"};
  for (int m = 0; m < 3; m++) {
    double len = m ? 12 : 20;
    dl.asks = 0.2; dl.whole = m == 2;
    if (!grow_it(names[m], 30, len, 1.2, 0, 0)) return;
    play(6);
    int s = first_shot(0);
    CHECK(s < 100, "%s: started after %d screens", names[m], s);
    smooth(s, nshot, 4, names[m]);
    CHECK(!waits_from(s + 10, NULL), "%s: waited %d times", names[m], waits_from(s + 10, NULL));
    // (back, while it comes: its table of times is fetched first. Where the site only sends it whole
    //  that's waited for a while, and it goes on without)
    int a = nshot, b = a;
    lv_video_seek(V, 1500);
    play(m == 2 ? 10 : 3);
    while (a < nshot && !(shot[a].num >= 43 && shot[a].num < 60)) a++;
    CHECK(a - b < (m == 2 ? 540 : 60), "%s: the seek came after %d screens", names[m], a - b);
    a += a == nshot ? -30 : 0;
    smooth(a + 14, nshot, 4, names[m]);
    if (m) in_sync(a + 14, nshot, names[m]);
    // (and on, past what's here)
    if (m < 2) {
      a = b = nshot;
      lv_video_seek(V, (int64_t)(len * 1000 * 0.75));
      play(3);
      while (a < nshot && !(pic_ms(shot[a].num) > len * 600 && !shot[a].buf)) a++;
      CHECK(a - b < 110, "%s: a seek past the download came after %d screens", names[m], a - b);
      smooth(a + 14, nshot, 4, names[m]);
    }
    grow_end();
  }
}
// (skipped ten seconds at a time while it's paused, some of it past what's here: each place is seen at once, without it being let go
//  on, and it stands there)
static void t_paused_skips(void) {
  static const char *const names[] = {"beeps.mp4", "beeps.webm", "end.mov", "frag.mp4", "sidx.mp4", "beeps.mp4", "beeps.webm"};
  for (int m = 0; m < 7; m++) for (int sys = 0; sys < 2; sys++) {
    const int here = m > 4; // (all of it on the card)
    const double len = m == 2 ? 12 : 20;
    if (sys && (m == 1 || m == 3 || m == 6)) continue; // (not the system player's kind)
    char what[60]; snprintf(what, sizeof what, "%s%s, %s", names[m], here ? " here" : "", sys ? "the system's" : "ours");
    dl.asks = 0.2; by_system = sys; lv_video_sys_only = sys; sys_takes = sys; sys_stale = 1; sys_piece = 8 * 1024;
    if (here ? !open_it(names[m], 30, 0) : !grow_it(names[m], 30, len, 1.2, 0, 0)) return;
    play(3);
    lv_video_pause(V, 1); play(0.4);
    static const double by[] = {4, 4, -3, 4, 4, -9, 6};
    double to = lv_video_bar(V) / 1000.0;
    for (int r = 0; r < 7; r++) {
      to += by[r]; if (to > len - 0.5) to = len - 0.5;
      const int a = nshot;
      lv_video_seek(V, (int64_t)(to * 1000));
      int k = 0;
      while (k < 400 && !(fabs(pic_ms(shot[nshot - 1].num) - to * 1000) < (here && !sys ? 90 : sys && m == 4 ? 4100 : 2100))) { play(1 / 59.94); k++; } // (the system's: to a piece it knows of)
      if (getenv("LV_SHOW")) printf("%s: to %.1f s: there after %d screens (%.0f ms)\n", what, to, k, pic_ms(shot[nshot - 1].num));
      CHECK(k < (here ? 60 : sys ? 260 : m < 3 ? 110 : 330), "%s, paused: %d screens after a skip to %.1f s it's at %.1f", what, nshot - a, to, pic_ms(shot[nshot - 1].num) / 1000);
      play(0.5);
      const int at = shot[nshot - 1].num, b = nshot;
      play(0.4);
      int went = 0; // (ours, while it comes: from the key frame up to the very place)
      for (int q = b; q < nshot; q++) went += shot[q].num != shot[q - 1].num;
      const double off = pic_ms(shot[nshot - 1].num) - to * 1000;
      CHECK((!went || (!here && !sys && off < 700) || (sys && went < 8)) && lv_video_paused(V), "%s: it goes on by itself, from %d to %d", what, at, shot[nshot - 1].num);
    }
    if (here) close_it(); else grow_end();
  }
  by_system = lv_video_sys_only = sys_takes = sys_stale = 0; sys_piece = 64 * 1024;
}
static void t_grow_skips(void) { // (skipped far past what's here, and back between: whatever way the file is made)
  static const char *const names[] = {"beeps.mp4", "end.mov", "beeps.webm", "frag.mp4", "sidx.mp4"}; // (the last two in fragments: up to two of them are fetched first)
  for (int m = 0; m < 5; m++) {
    const double len = m == 1 ? 12 : 20;
    dl.asks = 0.2;
    if (!grow_it(names[m], 30, len, 1.2, 0, 0)) return;
    play(3);
    CHECK(lv_video_anywhere(V), "%s: it can't go anywhere", names[m]);
    for (int r = 0; r < 3; r++) {
      const double to = len * (r == 0 ? 0.75 : r == 1 ? 0.4 : 0.6), b = nshot;
      int a = nshot;
      lv_video_seek(V, (int64_t)(to * 1000));
      play(m < 3 ? 3 : 6);
      while (a < nshot && !(fabs(pic_ms(shot[a].num) - to * 1000) < 2600 && !shot[a].buf)) a++;
      if (getenv("LV_SHOW")) printf("%s: to %.1f s: after %d screens, at %.0f ms (length %d)\n", names[m], to, a - (int)b, pic_ms(shot[nshot - 1].num), (int)lv_video_duration(V));
      CHECK(a - b < (m < 3 ? 100 : 320), "%s: to %.1f s: after %d screens, on picture %d", names[m], to, a - (int)b, shot[nshot - 1].num);
    }
    grow_end();
  }
}
static void t_grow_eases(void) { // (a picture takes 29 ms of the 33 there are, and three tenths more while the download beside it comes at full speed: that steps back before one is late, as long as there's enough here)
  dl.costs = 0.3;
  if (!grow_it("beeps.webm", 30, 20, 2, 0, 0)) return;
  play(3);
  soft_us = 29000;
  play(12);
  int s = first_shot(0);
  if (getenv("LV_SHOW")) printf("%s: eased for %.1f s\n", test, dl.eased * 0.05);
  smooth(s, nshot, 4, "a download beside a slow decoder");
  CHECK(dl.eased > 20 && !waits_from(s + 10, NULL), "eased %d times, waited %d", dl.eased, waits_from(s + 10, NULL));
  grow_end();
  soft_us = 9000;
  if (!grow_it("beeps.webm", 30, 20, 2, 0, 0)) return;
  dl.costs = 0.3;
  play(8);
  CHECK(!dl.eased, "asked to come slower with time to spare, %d times", dl.eased);
  grow_end();
}
static int64_t is_here(void) { // (how far it's here from where it plays on, without a gap)
  if (V->grow->done) return (int64_t)V->duration;
  pthread_mutex_lock(&V->mx);
  sw_look(V, now_us());
  const int64_t ms = sw_clock(V) - V->loop_at + V->ahead.lead;
  pthread_mutex_unlock(&V->mx);
  return ms < (int64_t)V->duration ? ms : (int64_t)V->duration;
}
static void t_grow_here(void) { // (how far it plays is what it says, however unevenly its bytes lie: the last third is ten times as big)
  dl.stop_at = 4; dl.stop_for = 60;
  if (!grow_it("uneven.mov", 30, 12, 1.5, 0, 0)) return;
  play(14);
  int here = (int)is_here(), share = (int)((double)dl.g.have * 12000 / (double)dl.g.total);
  CHECK(lv_video_buffering(V), "it isn't waiting at %d of %d ms", (int)lv_video_pos(V), here);
  if (getenv("LV_SHOW")) printf("%s: stands at %d ms; it said %d; by its share of the bytes %d\n", test, (int)lv_video_pos(V), here, share);
  CHECK(here - (int)lv_video_pos(V) > -200 && here - (int)lv_video_pos(V) < 700, "stands at %d ms, and it said %d", (int)lv_video_pos(V), here);
  CHECK(share < here - 2000, "the file isn't uneven: %d by its bytes, %d", share, here);
  grow_end();
  if (!grow_it("a.mov", 30, 12, 8, 0, 0)) return;
  play(3);
  CHECK(dl.g.done && is_here() == (int64_t)lv_video_duration(V), "all here, and it says %d", (int)is_here());
  grow_end();
}
static void *stop_soon(void *a) { sleep_us(1000000); dl.g.stop = 1; return NULL; }
static void t_grow_unwanted(void) { // (nothing comes, and nobody wants it any more: its opening gives up at once)
  pthread_t t;
  dl.stop_at = 0; dl.stop_for = 30;
  pthread_create(&t, NULL, stop_soon, NULL);
  int64_t t0 = vtime;
  no_opening = 1;
  CHECK(!grow_it("a.mov", 30, 12, 1, 0, 0), "it opened");
  no_opening = 0;
  CHECK(vtime - t0 < 1200000, "it gave up after %d ms", (int)((vtime - t0) / 1000));
  pthread_join(t, NULL);
  grow_end();
}
static void t_grow_round(void) { // (one that's only just here as it ends: no wait as it goes round, in the system's player's stead or not)
  static const char *const names[] = {"clip.mov", "beeps.mp4", "end.mov", "beeps.webm", "frag.mp4", "sidx.mp4"}; static const double len[] = {2, 20, 12, 20, 20, 20};
  for (int m = 0; m < 6; m++) for (int f = 0; f < 2; f++) {
    if (!grow_it(names[m], 30, len[m], f ? 1.12 : 3, 60000, 1)) return;
    play(len[m] * 2.6 + 4);
    int back = 0, stood = 0;
    for (int k = 1; k < nshot; k++) if (shot[k].num >= 0 && shot[k].num < shot[k - 1].num) {
      int j = k; while (j < nshot && shot[j].num == shot[k].num) j++;
      int i = k - 1; while (i > 0 && shot[i].num == shot[k - 1].num) i--;
      if (getenv("LV_SHOW")) printf("%s %d: round from %d to %d, the last stood %d screens, the first %d, buffering %d\n", names[m], f, shot[k - 1].num, shot[k].num, k - 1 - i, j - k, shot[k].buf);
      back++; if (k - 1 - i > stood) stood = k - 1 - i;
      CHECK(!shot[k].buf && !shot[k - 1].buf, "%s: it waited as it went round", names[m]);
    }
    CHECK(back >= 2 && stood <= (m < 4 ? 4 : 7), "%s: %d rounds, the last picture stood for %d screens", names[m], back, stood);
    grow_end();
  }
}
static void t_grow_loop(void) { // (a clip that comes slowly: round again whole once it's here)
  if (!grow_it("clip.mov", 30, 2, 0.8, 100000, 1)) return;
  play(12);
  int back = 0;
  for (int k = 1; k < nshot; k++) back += shot[k].num < shot[k - 1].num && shot[k].num >= 0;
  CHECK(back >= 3, "%d rounds", back);
  in_sync(nshot - 60, nshot - 1, "a clip that came slowly");
  grow_end();
}

static void t_ids(void) { // (each one opened is told apart from the last, which often had the same address)
  unsigned was = 0;
  CHECK(lv_video_id(NULL) == 0, "no video has a number");
  for (int k = 0; k < 3; k++) {
    if (!open_it("a.mov", 30, 0)) return;
    unsigned id = lv_video_id(V);
    CHECK(id && id != was, "the last one's number: %u", id);
    was = id;
    close_it();
  }
}

// ---- anything at any time ----
static void t_any(void) {
  static const char *const names[] = {"a.mov", "vp9.mkv", "mp4v.avi", "clip.mov", "shortsnd.mov", "mute.mov", "hole.mkv", "longgop.mov"};
  int runs = getenv("LV_RUNS") ? atoi(getenv("LV_RUNS")) : 40;
  for (int n = 0; n < runs; n++) {
    int m = rand_to(8), grow = rand_to(3) == 0;
    dec_us = 2000 + rand_to(30000); soft_us = 3000 + rand_to(40000); card_us = 200 + rand_to(4000);
    if (grow) { if (rand_to(3) == 0) { dl.stop_at = rand_to(4); dl.stop_for = 1 + rand_to(4); } if (rand_to(5) == 0) dl.fail_at = 1 + rand_to(5); }
    if (!(grow ? grow_it(names[m], 30, 8, 0.5 + rand_to(30) / 10.0, rand_to(200000), rand_to(2)) : open_it(names[m], 30, rand_to(2)))) { if (grow) grow_end(); continue; }
    for (int k = rand_to(40); k > 0; k--) {
      switch (rand_to(9)) {
        case 0: lv_video_seek(V, rand_to(13000)); break;
        case 1: lv_video_pause(V, !lv_video_paused(V)); break;
        case 2: lv_video_set_speed(V, 100 << rand_to(3)); break;
        case 3: for (int q = rand_to(30); q > 0; q--) { lv_video_scrub(V, rand_to(12000)); screen_goes_by(); } break;
        case 4: card_stops = rand_to(700000); break;
        case 5: lv_video_set_loop(V, rand_to(2)); break;
        default: break;
      }
      play(rand_to(60) / 60.0);
    }
    // (whatever went on: left alone, it plays)
    lv_video_set_speed(V, 100); lv_video_pause(V, 0); lv_video_seek(V, 300);
    int stood = 1;
    for (int k = 0; k < 40 && stood; k++) {
      const int a = nshot;
      int new = 0;
      play(0.5);
      for (int q = a + 1; q < nshot; q++) new += shot[q].num != shot[q - 1].num;
      stood = shot[nshot - 1].num < 25 && new < 10 && !lv_video_ended(V); // (a download broken off at once: what there is of it, round and round, never comes so far)
    }
    CHECK(!stood, "run %d: %s%s stands on picture %d", n, names[m], grow ? ", growing" : "", shot[nshot - 1].num);
    if (grow) grow_end(); else close_it();
  }
}

// (one that's streamed, as it's watched: faster and back, held for faster, ten seconds on and back, round and round or not, left in
//  the middle of any of that and come back to, by one player and then the other, while it still comes. Whatever went on, and
//  however often it's opened again, it plays, and twice as fast when it's told to)
static int again_on(const char *name, int loop, int sys) { // (the same download, opened once more)
  nshot = nheard = 0;
  room_was = room[1];
  sys_takes = by_system = sys;
  V = lv_video_open_growing(dl.from, &dl.g, loop, sys);
  CHECK(V != NULL, "%s: not opened again%s", name, sys ? " by the system's player" : "");
  step = V ? GRAIN * 48000.0 / V->per_s : GRAIN;
  return V != NULL;
}
static int goes_on(int least, double secs, const char *name, const char *what, int n) { // (within so long, half a second with at least so many new pictures)
  int new = 0;
  for (double t = 0; t < secs && new < least; t += 0.5) {
    const int a = nshot;
    new = 0;
    play(0.5);
    for (int k = a + 1; k < nshot; k++) new += shot[k].num != shot[k - 1].num;
  }
  CHECK(new >= least, "run %d: %s: %s: %d new pictures in half a second, on %d; speed %d, hold %d, %d waiting, %d ready, sound %d and %d, back %d, cut %d, end %d%d, round %d at %d of %d", n, name, what, new, shot[nshot - 1].num, V->speed, V->hold, V->vq_n, V->pic_qn, V->ring_n, V->aq_n, V->snd_back, V->cut, V->eof, V->ended, V->loop, (int)V->loop_at, (int)V->loop_len);
  return new >= least;
}
static void t_streams(void) {
  static const char *const names[] = {"a.mov", "longgop.mov", "end.mov", "clip.mov", "sixty.mov", "shortsnd.mov", "vp9.mkv", "a.mov"};
  const int runs = getenv("LV_RUNS") ? atoi(getenv("LV_RUNS")) : 24;
  for (int n = 0; n < runs; n++) {
    const int m = rand_to(8), loop = m == 3 || rand_to(3) == 0, first = m != 6 && rand_to(4) == 0;
    dec_us = 3000 + rand_to(9000); soft_us = 3000 + rand_to(12000); card_us = 200 + rand_to(2000);
    const double sp = 1.1 + rand_to(60) / 10.0; const int64_t head = rand_to(200000);
    grow_begin(names[m], 30, m == 3 ? 2 : m == 4 ? 16 : 12, sp, head);
    for (int part = 0; part < 3 && !bad; part++) {
      if (!again_on(names[m], loop, part ? m != 6 && rand_to(5) == 0 : first)) break;
      if (part) lv_video_seek(V, rand_to(6000));
      for (int k = rand_to(24); k > 0; k--) {
        switch (rand_to(8)) {
          case 0: case 1: lv_video_set_speed(V, V->speed == 100 ? 200 : V->speed == 200 ? 400 : 100); break;
          case 2: { const int was = V->speed; lv_video_set_speed(V, 200); play(rand_to(90) / 60.0); lv_video_set_speed(V, was); break; }
          case 3: lv_video_seek(V, (int64_t)lv_video_pos(V) + 10000); break;
          case 4: lv_video_seek(V, (int64_t)lv_video_pos(V) - 10000); break;
          case 5: lv_video_set_loop(V, rand_to(2)); break;
          case 6: lv_video_pause(V, !lv_video_paused(V)); break;
          default: break;
        }
        play(rand_to(90) / 60.0);
      }
      if (rand_to(3)) { // (else it's left like that)
        lv_video_set_loop(V, 1); lv_video_pause(V, 0); lv_video_set_speed(V, 100);
        if (rand_to(2) || lv_video_ended(V)) lv_video_seek(V, 200);
        if (goes_on(12, 14, names[m], "at its usual speed", n) && V->sw && strcmp(names[m], "clip.mov")) {
          lv_video_set_speed(V, 200);
          goes_on(14, 12, names[m], "twice as fast", n);
          CHECK(V->speed == 200, "run %d: %s: not twice as fast", n, names[m]);
        }
      }
      close_it();
      sys_takes = by_system = 0;
    }
    grow_end();
    if (bad) return;
  }
}

// ---- the system's player, on a file that's still coming ----
// (skipped to ms: the screens until it plays from there, no further off than `near` ms; -1: it doesn't)
static int sys_skip(int64_t ms, double secs, int near, const char *what) {
  const int a = nshot, jumps = sys.jumps;
  lv_video_seek(V, ms);
  play(secs);
  int k = a + 1, there = -1;
  for (; k < nshot && there < 0; k++) if (!shot[k].buf && shot[k].num >= 0 && fabs(pic_ms(shot[k].num) - (double)ms) < near && shot[k].num != shot[k - 1].num) there = k - a;
  // (the drawing thread waits for none of it)
  for (k = a + 1; k < nshot; k++) if (shot[k].at - shot[k - 1].at > 2.5 * SCREEN) { fail("%s: to %d ms: the screen stood still for %d ms", what, (int)ms, (int)((shot[k].at - shot[k - 1].at) / 1000)); break; }
  if (getenv("LV_SHOW")) printf("%s: %s: to %d ms: after %d screens, at %d ms, sent %d times, first read at %lld\n", test, what, (int)ms, there, (int)lv_video_pos(V), sys.jumps - jumps, sys.nfrom ? (long long)sys.from[0] : -1);
  CHECK(there >= 0, "%s: to %d ms: not there after %.1f s: at %d ms, on picture %d%s", what, (int)ms, secs, (int)lv_video_pos(V), shot[nshot - 1].num, lv_video_buffering(V) ? ", waiting" : "");
  if (there >= 0) CHECK(llabs((int64_t)lv_video_pos(V) - ms) < near + (int64_t)(secs * 1000), "%s: to %d ms: it says it's at %d", what, (int)ms, (int)lv_video_pos(V));
  return there;
}
static void by_the_system(int on) { sys_takes = by_system = on; }
static void t_sys_grow(void) { // (it comes slower than it plays: it stands still before there's nothing left, and plays on by itself; every picture of it is shown, in order)
  static const char *const names[] = {"a.mov", "end.mov", "refs9.mov", "frag.mp4"};
  by_the_system(1);
  for (int m = 0; m < 4; m++) {
    const double len = m < 2 ? 12 : m == 2 ? 6 : 20;
    sys_lazy = m & 1;
    dl.asks = 0.2;
    if (!grow_it(names[m], 30, len, 0.8, m == 1 ? 0 : 100000, 0)) return;
    play(len * 1.25 + 9);
    const int s = first_shot(0);
    int screens = 0, back = 0, left = 0;
    const int waits = waits_from(s, &screens);
    for (int k = s + 1; k < nshot; k++) { back += shot[k].num < shot[k - 1].num; left += shot[k].num > shot[k - 1].num + 1; }
    if (getenv("LV_SHOW")) printf("%s: %s: began after %d screens, waited %d times, %d screens; at %d ms, picture %d; %s index\n", test, names[m], s, waits, screens, (int)lv_video_pos(V), shot[nshot - 1].num, V->found ? "its" : "no");
    CHECK(!V->sw && (m == 3 || V->found), "%s: not by the system's player, or without its index", names[m]);
    CHECK(!back && left < 3, "%s: %d backward, %d left out", names[m], back, left);
    CHECK(s < (m == 3 ? 300 : 60) && waits < 6, "%s: began after %d screens, waited %d times", names[m], s, waits);
    CHECK(shot[nshot - 1].num >= (int)(len * 30) - 4 && lv_video_ended(V), "%s: it ends on picture %d", names[m], shot[nshot - 1].num);
    grow_end();
  }
}
static void t_sys_skips(void) { // (sent far past what's here, and back, and somewhere else before it's there: whatever it reads meanwhile)
  static const char *const names[] = {"a.mov", "end.mov", "longgop.mov", "long60.mov", "frag.mp4"};
  by_the_system(1);
  for (int m = 0; m < 10; m++) {
    const char *const name = names[m % 5];
    const int len = m % 5 == 3 ? 50000 : m % 5 == 4 ? 20000 : 12000, key = m % 5 == 2 ? 12000 : 2100;
    char what[80];
    sys_exact = m & 1; sys_lazy = m >> 1 & 1; sys_piece = m < 5 ? 64 * 1024 : 16 * 1024;
    snprintf(what, sizeof what, "%s, %d", name, m);
    dl.asks = 0.25;
    if (!grow_it(name, m % 5 == 3 ? 60 : 30, len / 1000.0, 1.3, 60000, 0)) return;
    play(1.5);
    if (m % 5 == 2) { sys_skip(8000, 6, 8100, what); grow_end(); continue; } // (one key frame in all of it: only back to that)
    if (m % 5 == 4) play(1.5); // (it has to look for its times all over the file first)
    int n = sys_skip(len * 3 / 4, 4, key, what);
    CHECK(n < (m % 5 == 4 ? 240 : 110), "%s: far on: after %d screens", what, n);
    n = sys_skip(len / 3, 4, key, what);
    CHECK(n < (m % 5 == 4 ? 240 : 110), "%s: back: after %d screens", what, n);
    lv_video_seek(V, len * 9 / 10); play(0.1);
    lv_video_seek(V, len / 5); play(0.15);
    n = sys_skip(len * 6 / 10, 4, key, what);
    CHECK(n < (m % 5 == 4 ? 240 : 130), "%s: the last of three: after %d screens", what, n);
    lv_video_pause(V, 1); play(0.3);
    lv_video_seek(V, len / 2); play(4);
    CHECK(lv_video_paused(V) && llabs((int64_t)lv_video_pos(V) - len / 2) < key + 100 && fabs(pic_ms(shot[nshot - 1].num) - len / 2) < key + 100, "%s: sent on while paused: at %d ms, on picture %d", what, (int)lv_video_pos(V), shot[nshot - 1].num);
    CHECK(shot[nshot - 1].num == shot[nshot - 40].num, "%s: it plays while it's paused", what);
    lv_video_pause(V, 0); play(1);
    CHECK(shot[nshot - 1].num != shot[nshot - 40].num, "%s: it stands still after a pause", what);
    grow_end();
  }
  sys_exact = sys_lazy = 0; sys_piece = 64 * 1024;
}
static void t_sys_offline(void) { // (the network's gone in the middle: back to what's here, which it can't be sent to as it is: said to have failed, so it's opened anew)
  by_the_system(1);
  dl.fail_at = 6; dl.back_at = 60; dl.g.again = 1;
  if (!grow_it("a.mov", 30, 12, 0.9, 60000, 0)) return;
  play(11);
  CHECK(lv_video_buffering(V) && !lv_video_failed(V), "the network's gone: it doesn't wait");
  lv_video_seek(V, 200);
  play(9);
  CHECK(lv_video_failed(V) || (!lv_video_buffering(V) && lv_video_pos(V) < 2500), "sent back to what's here: at %d ms, neither playing nor said to be stuck", (int)lv_video_pos(V));
  grow_end();
}

// ---- in software, more than there's time for ----
static void t_kinds(void) { // (every kind of video there is: seen and heard, by FFmpeg)
  static const char *const names[] = {"hevc.mp4", "av1.webm", "ms.avi", "wm.mkv", "m2.mkv", "flv.mkv", "mj.avi", "h263.mkv", "flv.flv", "mpeg.mpg", "wm.wmv", "h264.ts", "h264.flv",
    "dv.avi", "pro.mov", "rle.mov", "huff.avi", "ut.avi", "cram.avi", "rle.avi", "svq.mov", "h261.mkv", "screen.flv", "dnx.mov", "h264dts.mkv", "h264hd.mkv", "h264latm.ts", "disc.mpg"};
  int n = 0;
  for (int k = 0; k < (int)(sizeof names / sizeof *names); k++) {
    if (access(media(names[k]), F_OK)) continue; // (this ffmpeg can't make it)
    if (!open_it(names[k], 30, 0)) continue;
    play(3);
    const int s = first_shot(0);
    CHECK(V->sw && V->hw == !strncmp(names[k], "h264", 4) && V->as >= 0 && s < 30, "%s: by ours %d, by the chip %d, its sound %d, began after %d screens", names[k], V->sw, V->hw, V->as, s);
    smooth(s + 6, nshot, 4, names[k]);
    CHECK(abs(shot[nshot - 1].num - (int)((nshot - s) * 30 / 59.94)) < 6, "%s: on picture %d after %d screens", names[k], shot[nshot - 1].num, nshot - s);
    if (strncmp(names[k], "h264.", 5)) beeps_in(s, 2, names[k]); // (and heard, with its picture)
    const int a = nshot;
    lv_video_seek(V, 1000); play(1);
    CHECK(!look(a + 30, nshot).back && shot[nshot - 1].num > 44 && shot[nshot - 1].num < 62, "%s: on picture %d a second after a seek to 1.0", names[k], shot[nshot - 1].num);
    close_it();
    n++;
  }
  CHECK(n >= 4, "only %d kinds tried", n);
}
static void t_one_at_a_time(void) { // (no memory for several pictures at once: one, then, and it plays)
  static const char *const names[] = {"vp9.mkv", "hevc.mp4", "ten.mov"};
  one_at_a_time = 1;
  for (int k = 0; k < 3; k++) {
    if (access(media(names[k]), F_OK) || !open_it(names[k], 30, 0)) continue;
    CHECK(V->vctx->thread_count == 1, "%s: %d at a time", names[k], V->vctx->thread_count);
    play(1.6); smooth(first_shot(0) + 6, nshot, 4, names[k]);
    close_it();
  }
  one_at_a_time = 0;
}
static void t_halved(void) { // (1440p: more than a frame holds, so half of it each way)
  if (!open_it("four.mkv", 30, 0)) return;
  CHECK(V->pic_cap <= 1920 * 1088 * 3 / 2, "a frame of %u bytes", V->pic_cap);
  play(2.5);
  CHECK(lv_video_width(V) == 1280 && lv_video_height(V) == 720, "2560x1440 shown as %dx%d", lv_video_width(V), lv_video_height(V));
  in_sync(first_shot(0) + 2, nshot, "1440p"); smooth(first_shot(0) + 6, nshot, 3, "1440p");
  close_it();
}
// (sixty a second that take longer than there is: every other one, evenly, whether the others can be left out or not)
static void t_sixty_soft(void) {
  static const struct { const char *name; int secs, us, half; } m[] = {{"v60.mkv", 8, 12000, 0}, {"v60.mkv", 8, 15500, 0}, {"sixty.mov", 16, 12000, 0}, {"sixty.mov", 16, 19000, 1}, {"sixty.mov", 16, 23000, 1}};
  for (int k = 0; k < 5; k++) {
    soft_us = m[k].us;
    fps = 60; nshot = nheard = 0; room_was = room[1];
    V = lv_video_open_as(media(m[k].name), NULL, NULL, 0, 2);
    CHECK(V && V->sw && !V->hw, "%s in software", m[k].name);
    if (!V) return;
    play(m[k].secs);
    const int a = nshot - 240, b = nshot - 30;
    int n = 0, back = 0, odd = 0, run = 0;
    for (int q = a; q < b; q++) {
      if (shot[q].num == shot[q - 1].num) { run++; continue; }
      n++; back += shot[q].num < shot[q - 1].num; odd += m[k].half && run != 1; run = 0;
    }
    if (getenv("LV_SHOW")) printf("%s: %s at %d us: %d pictures in %d screens, %d odd, %d back; by %d\n", test, m[k].name, m[k].us, n, b - a, odd, back, V->thin.by);
    CHECK(!back && (m[k].half ? n >= (b - a) / 2 - 4 && n <= (b - a) / 2 + 4 && odd < 8 : n > (b - a) * 9 / 10), "%s, %d us a picture: %d of them in %d screens, %d odd, %d backward", m[k].name, m[k].us, n, b - a, odd, back);
    close_it();
  }
}

// ---- made ready first ----
static LvKeep kept_at = {NULL, 1, 1 << 28};
static char kept_dir[300];
static int kept_files(int64_t *size, int *locked) { // (what's there now; how big the last of it, and whether it's encrypted)
  char cmd[700], line[600];
  int n = 0;
  snprintf(cmd, sizeof cmd, "ls -d %s/*/* 2>/dev/null", kept_dir);
  FILE *p = popen(cmd, "r");
  while (p && fgets(line, sizeof line, p)) {
    line[strcspn(line, "\n")] = 0;
    FILE *f = fopen(line, "r"); char h[4] = "";
    if (f) { if (fread(h, 1, 4, f) == 4 && locked) *locked = !memcmp(h, "LVX1", 4); fseek(f, 0, SEEK_END); if (size) *size = ftell(f); fclose(f); }
    n++;
  }
  if (p) pclose(p);
  return n;
}
static void kept_begin(void) {
  snprintf(kept_dir, sizeof kept_dir, "/tmp/player-ready-%d", (int)getpid());
  kept_at.dir = kept_dir; lv_video_ready = &kept_at;
  soft_us = 60000; easy_us = 5000; make_us = 50000; code_us = 10000;
}
static void kept_end(void) {
  char cmd[400];
  snprintf(cmd, sizeof cmd, "rm -r /tmp/player-ready-%d 2>/dev/null", (int)getpid());
  if (system(cmd)) {}
  lv_video_ready = NULL;
}
static int kept_gone(void) { for (int t = 0; t < 400 && lv_video_reap(); t++) sleep_us(10000); return !lv_video_reap(); }
static void t_ready(void) { // (it takes twice as long as it lasts: waited for, once, then played as any other; and there at once the next time)
  kept_begin();
  int64_t t = vtime, size = 0;
  if (!open_it("big.mkv", 30, 0)) { kept_end(); return; }
  CHECK(V->maker && lv_video_making(V) && vtime - t < 3500000, "made ready: %d, after %d ms", V->maker != NULL, (int)((vtime - t) / 1000));
  int waits = 0;
  for (int w; lv_video_making(V) && nshot < 1200; waits = w) { screen_goes_by(); w = lv_video_waits(V); CHECK(!lv_video_making(V) || (w >= waits - 3 && w <= 100), "%d %% of the wait, after %d", w, waits); if (!lv_video_making(V)) break; }
  const int s = nshot; // (its first picture's there already, and stands still)
  CHECK(first_shot(0) < 80 && shot[s - 1].num == 0, "the first picture is there after %d screens, %d as it begins", first_shot(0), shot[s - 1].num);
  if (getenv("LV_SHOW")) printf("%s: began after %.1f s, %d pictures made by then; %s\n", test, (double)(vtime - t) / 1e6, made_now, V->was);
  CHECK(waits > 50, "it said %d %% at most", waits);
  play(7);
  in_sync(s + 2, s + 330, "made ready"); smooth(s + 6, s + 330, 3, "made ready");
  CHECK(!waits_from(s + 1, NULL) && lv_video_ended(V) && shot[nshot - 1].num == 179, "it waited %d times, ended on picture %d", waits_from(s + 1, NULL), shot[nshot - 1].num);
  CHECK(llabs((int64_t)lv_video_duration(V) - 6000) < 60 && lv_video_width(V) * 720 / 1300 / 4 == lv_video_height(V) / 4, "%d ms long, %d x %d", (int)lv_video_duration(V), lv_video_width(V), lv_video_height(V));
  close_it();
  CHECK(strstr(lv_video_told(), "vp8 1300x720 30 fps") && strstr(lv_video_told(), "made ready"), "said of it: %s", lv_video_told());
  CHECK(kept_files(&size, NULL) == 1 && size > 50000, "%d files kept, of %d KB", kept_files(NULL, NULL), (int)(size >> 10));
  const int made = made_now;
  t = vtime;
  if (open_it("big.mkv", 30, 1)) {
    CHECK(!V->maker && vtime - t < 400000 && made_now == made, "the next time: made again %d, after %d ms", V->maker != NULL, (int)((vtime - t) / 1000));
    play(8); smooth(first_shot(0) + 6, 300, 3, "made ready before");
    CHECK(shot[nshot - 1].num > 30 && shot[nshot - 1].num < 80 && !lv_video_ended(V), "it doesn't loop: on picture %d", shot[nshot - 1].num);
    close_it();
  }
  // (what's kept can't be read: made anew)
  char cmd[600];
  snprintf(cmd, sizeof cmd, "for f in %s/*/*; do echo nothing > \"$f\"; done", kept_dir);
  if (system(cmd)) {}
  if (open_it("big.mkv", 30, 0)) { CHECK(V->maker != NULL, "what couldn't be read is still played"); close_it(); }
  CHECK(kept_gone() && !kept_files(NULL, NULL), "%d files left of one that was closed while it was made", kept_files(NULL, NULL));
  kept_end();
}
static void t_ready_skips(void) { // (sent past what's made: it waits, and is there; and back at once)
  kept_begin();
  if (!open_it("big.mkv", 30, 0)) { kept_end(); return; }
  play(3);
  int a = nshot;
  lv_video_seek(V, 5000); play(10);
  while (a < nshot && shot[a].num < 145) a++;
  CHECK(a < nshot && lv_video_ended(V), "sent to 5.0 s: at %d ms, on picture %d, ended %d", (int)lv_video_pos(V), shot[nshot - 1].num, lv_video_ended(V));
  a = nshot;
  lv_video_seek(V, 1000); play(1);
  CHECK(abs(shot[nshot - 1].num - 59) < 6 && !look(a + 25, nshot).back, "back to 1.0 s: on picture %d a second later", shot[nshot - 1].num);
  close_it();
  kept_end();
}
static void t_ready_locked(void) { // (a vault's own, encrypted: what's made of it is too, with the same key)
  static uint8_t key[32] = {5, 4, 3, 2, 1};
  char at[600];
  size_t n;
  int locked = 0;
  kept_begin();
  uint8_t *all = lv_read_all(media("big.mkv"), NULL, &n);
  snprintf(at, sizeof at, "%s-locked.mkv", kept_dir);
  CHECK(all && lv_write_all(at, key, all, n) == 0, "the encrypted one couldn't be made");
  free(all);
  for (int k = 0; k < 2; k++) {
    fps = 30; nshot = nheard = 0; room_was = room[1];
    V = lv_video_open(at, key, 0);
    CHECK(V && (V->maker == NULL) == k, "the encrypted one: %s", V ? k ? "made twice" : "not made ready" : "not opened");
    if (!V) break;
    CHECK(kept_files(NULL, &locked) == 1 && locked, "what's made of an encrypted one can be read by anyone");
    play(k ? 3 : 14); smooth(first_shot(0) + 6, first_shot(0) + 150, 3, "encrypted");
    close_it();
  }
  remove(at);
  kept_end();
}
static void t_ready_comes(void) { // (while it's still coming; and where nothing that's looked at may stay)
  for (int k = 0; k < 2; k++) {
    int locked = 0;
    kept_begin();
    lv_video_secret = k;
    dl.asks = 0.2; grow_name = 77;
    if (!grow_it("big.mkv", 30, 6, 1.5, 0, 0)) break;
    CHECK(V->maker != NULL, "%s: not made ready", k ? "secret" : "coming");
    CHECK(kept_files(NULL, &locked) == 1 && locked == k, "%s: encrypted %d", k ? "secret" : "coming", locked);
    play(16);
    CHECK(lv_video_ended(V) && shot[nshot - 1].num == 179, "%s: ended on picture %d", k ? "secret" : "coming", shot[nshot - 1].num);
    smooth(first_shot(0) + 6, first_shot(0) + 330, 3, k ? "secret" : "coming");
    grow_end();
    CHECK(kept_gone() && kept_files(NULL, NULL) == !k, "%s: %d files kept", k ? "secret" : "coming", kept_files(NULL, NULL));
    kept_end();
  }
  lv_video_secret = 0; grow_name = 0;
}
// (whoever asked for it no longer wants it: at once, whatever it's at, and nothing's left behind)
static volatile int64_t unwant_at;
static void *unwant_main(void *p) { sleep_until(unwant_at); lv_video_unwanted(1); return NULL; }
static void t_ready_unwanted(void) {
  kept_begin();
  static const int after[] = {30, 400, 900, 1500, 1700, 1900, 2100, 2300, 2600, 3200};
  for (int k = 0; k < 10; k++) {
    pthread_t th;
    unwant_at = vtime + after[k] * 1000;
    pthread_create(&th, NULL, unwant_main, NULL);
    room_was = room[1];
    V = lv_video_open(media("big.mkv"), NULL, 0);
    const int64_t took = vtime - unwant_at;
    CHECK(took < 700000, "unwanted after %d ms: %d ms more", after[k], (int)(took / 1000));
    if (!V) CHECK(!lv_video_reap() || kept_gone(), "unwanted after %d ms: its threads stay", after[k]);
    while (vtime < unwant_at) sleep_us(10000);
    sleep_us(100000);
    pthread_join(th, NULL);
    if (V) close_it();
    lv_video_unwanted(0);
    lv_video_pool_trim();
    CHECK(kept_gone() && !kept_files(NULL, NULL), "unwanted after %d ms: %d files left", after[k], kept_files(NULL, NULL));
    CHECK(!nthreads && room[1] == room_was, "unwanted after %d ms: %d threads, %d KB left", after[k], nthreads, (room_was - room[1]) / 1024);
  }
  kept_end();
}
static void t_ready_full(void) { // (no room on the card, or none halfway: as it is, or as far as it got; nothing hangs)
  kept_begin();
  card_free = 50 << 20;
  if (open_it("big.mkv", 30, 0)) { CHECK(!V->maker, "made ready with no room for it"); play(3); close_it(); }
  card_free = 4000000000ll;
  for (int k = 0; k < 3; k++) {
    card_takes = k * 60000;
    V = NULL;
    fps = 30; nshot = nheard = 0; room_was = room[1];
    V = lv_video_open(media("big.mkv"), NULL, k == 2);
    CHECK(V != NULL, "the card's full after %d KB: not opened", k * 60);
    if (V) { play(8); CHECK(first_shot(0) < nshot, "the card's full after %d KB: nothing shown", k * 60); close_it(); }
    CHECK(kept_gone() && !kept_files(NULL, NULL), "the card's full after %d KB: %d files left", k * 60, kept_files(NULL, NULL));
  }
  card_takes = -1;
  kept_end();
}
static void t_ready_forget(void) { // (a deleted video: what was made of it goes too, as soon as no player has it open. And what a crash left half made goes before the next)
  char cmd[1200];
  kept_begin();
  snprintf(cmd, sizeof cmd, "mkdir -p %s/00 && echo half > %s/00/0123456789abcdef.part.mkv && echo half > %s/00/1123456789abcdef.now.mkv", kept_dir, kept_dir, kept_dir);
  CHECK(!system(cmd) && kept_files(NULL, NULL) == 2, "no halves put there");
  if (!open_it("big.mkv", 30, 0)) { kept_end(); return; }
  CHECK(kept_files(NULL, NULL) == 1, "%d files as the first is made", kept_files(NULL, NULL));
  while (lv_video_making(V) && nshot < 1200) screen_goes_by();
  play(8);
  close_it();
  CHECK(kept_gone() && kept_files(NULL, NULL) == 1, "%d kept", kept_files(NULL, NULL));
  if (open_it("big.mkv", 30, 0)) {
    CHECK(!V->maker, "made again");
    play(1);
    lv_video_forget(media("big.mkv"));
    lv_video_forget(media("four.mkv")); // (nothing was made of that)
    play(1);
    CHECK(kept_files(NULL, NULL) == 1, "gone while it plays");
    close_it();
    CHECK(kept_gone() && !kept_files(NULL, NULL), "%d left of one that was deleted", kept_files(NULL, NULL));
  }
  kept_end();
}
static void t_why(void) { // (one that can't be played: why, and whether it never will)
  char dir[200], cmd[1200], f[300];
  int ever = -1;
  snprintf(dir, sizeof dir, "/tmp/player-why-%d", (int)getpid());
  // (the same noise each time: now and then /dev/urandom's held the start of a sound file, and FFmpeg opened it)
  CHECK(!mkdir(dir, 0700), "no folder made");
  snprintf(f, sizeof f, "%s/noise.mkv", dir);
  { FILE *o = fopen(f, "wb"); uint32_t r = 2463534242u; for (int k = 0; o && k < 200000; k++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; fputc((int)(r >> 11 & 255), o); } if (o) fclose(o); }
  snprintf(cmd, sizeof cmd, "cd %s && cp noise.mkv noise.mp4 && : > empty.webm && sed 's#V_VP9#V_XP9#' '%s' > kind.mkv", dir, media("four.mkv"));
  CHECK(!system(cmd), "no such files made");
  static const struct { const char *f, *why; int ever; } y[] = {{"noise.mkv", "damaged", 0}, {"noise.mp4", "damaged", 0}, {"empty.webm", "damaged", 0}, {"kind.mkv", "a kind the app doesn't know", 1}, {"none.mkv", "", 0}};
  for (int k = 0; k < 5; k++) {
    snprintf(f, sizeof f, "%s/%s", dir, y[k].f);
    LvVideo *v = lv_video_open(f, NULL, 0);
    const char *why = lv_video_why(&ever);
    CHECK(!v && strstr(why, y[k].why) && ever == y[k].ever, "%s: %s '%s', never %d", y[k].f, v ? "plays?" : "said", why, ever);
    if (v) lv_video_close(v);
  }
  if (open_it("four.mkv", 30, 0)) { CHECK(!lv_video_why(&ever)[0] && !ever, "one that plays: '%s'", lv_video_why(NULL)); play(1); close_it(); }
  snprintf(cmd, sizeof cmd, "rm -r /tmp/player-why-%d", (int)getpid());
  if (system(cmd)) {}
}

const struct { const char *name; void (*f)(void); } tests[] = { // (the longest first)
  {"kinds", t_kinds}, {"one_at_a_time", t_one_at_a_time}, {"halved", t_halved}, {"sixty_soft", t_sixty_soft}, {"ready", t_ready}, {"ready_skips", t_ready_skips}, {"ready_locked", t_ready_locked}, {"ready_comes", t_ready_comes},
  {"ready_unwanted", t_ready_unwanted}, {"ready_full", t_ready_full}, {"ready_forget", t_ready_forget}, {"why", t_why}, {"spare", t_spare},
  {"sys_skips", t_sys_skips}, {"sys_grow", t_sys_grow}, {"sys_offline", t_sys_offline},
  {"any", t_any}, {"slow_decoding", t_slow_decoding}, {"no_room", t_no_room},
  {"film", t_film}, {"index_last", t_index_last}, {"offset", t_offset}, {"rates", t_rates}, {"rate60", t_rate60},
  {"strips", t_strips}, {"tall", t_tall}, {"sys_round", t_sys_round},
  {"vp9", t_vp9}, {"mpeg4", t_mpeg4}, {"vp8_big", t_vp8_big}, {"vp8_tall", t_vp8_tall}, {"beeps", t_beeps}, {"mute", t_mute}, {"quiet", t_quiet},
  {"dual", t_dual}, {"loop", t_loop}, {"loop_off", t_loop_off}, {"woke", t_woke}, {"fast_coming", t_fast_coming}, {"fast_sound", t_fast_sound}, {"loop_uneven", t_loop_uneven}, {"loop_soft", t_loop_soft},
  {"short_sound", t_short_sound}, {"long_sound", t_long_sound}, {"hole", t_hole}, {"late_sound", t_late_sound},
  {"seek", t_seek}, {"seek_long", t_seek_long}, {"seek_no_times", t_seek_no_times}, {"seek_vp9", t_seek_vp9}, {"seek_mpeg4", t_seek_mpeg4},
  {"seek_paused", t_seek_paused}, {"seek_soon", t_seek_soon}, {"pause", t_pause}, {"speed", t_speed}, {"scrub", t_scrub},
  {"card_stops", t_card_stops}, {"busy_decoder", t_busy_decoder}, {"breaks_down", t_breaks_down}, {"pictures_no_chip", t_pictures_no_chip},
  {"even_motion", t_even_motion}, {"evenly", t_evenly}, {"too_many", t_too_many}, {"fast", t_fast}, {"order", t_order}, {"key_drops", t_key_drops}, {"written_late", t_written_late}, {"last_ones", t_last_ones}, {"pictures_grow", t_pictures_grow}, {"pictures_memory", t_pictures_memory}, {"pictures", t_pictures}, {"own_memory", t_own_memory}, {"nv12", t_nv12}, {"many_refs", t_many_refs}, {"too_many_refs", t_too_many_refs}, {"ten_bits", t_not_for_the_hardware},
  {"big", t_big}, {"big_room", t_big_room}, {"noted", t_noted}, {"level", t_level}, {"level_low", t_level_low}, {"sys_dumb", t_sys_dumb}, {"full_for_now", t_full_for_now}, {"sixty", t_sixty},
  {"stuck_reader", t_stuck_reader}, {"sound_port_busy", t_sound_port_busy}, {"nearly_too_slow", t_nearly_too_slow},
  {"grow_fast", t_grow_fast}, {"grow_slow", t_grow_slow}, {"grow_stops", t_grow_stops}, {"grow_fails", t_grow_fails}, {"grow_again", t_grow_again},
  {"grow_seek", t_grow_seek}, {"grow_pieces", t_grow_pieces}, {"grow_skips", t_grow_skips}, {"paused_skips", t_paused_skips}, {"grow_scrub", t_grow_scrub}, {"grow_index_last", t_grow_index_last}, {"grow_loop", t_grow_loop}, {"grow_round", t_grow_round},
  {"grow_webm", t_grow_webm}, {"grow_eases", t_grow_eases}, {"grow_here", t_grow_here}, {"grow_unwanted", t_grow_unwanted}, {"ids", t_ids}, {"streams", t_streams}, {"still_closing", t_still_closing}, {"unlucky_first", t_unlucky_first},
};
