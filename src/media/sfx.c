#include "sfx.h"
#include "quiet.h"
#include "../core/threads.h"
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/quick.h"

#define GRAIN 256 // (5 ms at 48 kHz: a tap is heard at once)
#define VOICES 10

static const char *NAMES[SFX_COUNT] = {"tick", "select", "back", "toggle", "open", "close", "tab", "error", "saved",
                                       "done", "delete", "slideshow", "more", "start", "milk"};
// how loud each is next to the others (the ticks are many, so soft)
static const int GAIN[SFX_COUNT] = {55, 80, 75, 70, 70, 70, 75, 85, 90, 85, 85, 80, 60, 85, 90};
// the least time between two of the same, in ms (a fast scroll is a patter, not a buzz)
static const int GAP[SFX_COUNT] = {45, 60, 60, 60, 120, 120, 80, 200, 300, 300, 200, 300, 200, 1000, 200};

typedef struct { int16_t *pcm; int frames, channels; } Clip;
static Clip clips[SFX_COUNT];
// A voice: its clip, how far in (in 1/256ths of a frame), how fast it goes through it (256 as made:
// more, higher and quicker; less, lower), how loud (percent), its tail cut short (a frame count, 0 not),
// and how much it's smoothed (0 not; up to 255, duller), with the smoothing's last sample
// It may wait before it starts (frames), slide in pitch as it goes (step added each grain), swell in
// (frames to full), and has a number of its own (to stop it early)
typedef struct { int clip, pos, step, gain, cut, soft, lp_l, lp_r, wait, glide, attack, fade, id; } Voice;
static Voice voices[VOICES];
// Each screen's own flavour of the sounds: as they are; softer and lower in what's looked at (the
// viewer, the reader, the slideshow); quicker, brighter and shorter in the Browser
static const struct { int step, gain, cut_pct, soft; } FLAVOR[3] = {{256, 100, 0, 0}, {238, 62, 0, 150}, {272, 100, 70, 0}};
static volatile int flavor;
void sfx_flavor(int f) { flavor = f < 0 || f > 2 ? 0 : f; }
static SceKernelLwMutexWork mutex_work;
static SceUID wake = -1; // (the mixer sleeps on it while nothing plays; a sound wakes it)
static volatile int volume; // (0 until it's set: main())
static uint64_t last[SFX_COUNT];
static int ready;

// A WAV's samples (16-bit PCM, its data chunk found by name).
static void load(Clip *to, const char *dir, int id) {
  char path[96];
  snprintf(path, sizeof path, "%s/%s.wav", id == SFX_MILK ? "app0:sounds" : dir, NAMES[id]); // (that one's the same in every pack)
  FILE *f = fopen(path, "rb");
  if (!f) return;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(n);
  if (!b || fread(b, 1, n, f) != (size_t)n || n < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { free(b); fclose(f); return; }
  fclose(f);
  int channels = 1;
  long at = 12;
  while (at + 8 <= n) {
    uint32_t sz = b[at + 4] | b[at + 5] << 8 | b[at + 6] << 16 | (uint32_t)b[at + 7] << 24;
    if (!memcmp(b + at, "fmt ", 4) && at + 12 <= n) channels = b[at + 10];
    if (!memcmp(b + at, "data", 4)) {
      long len = (long)sz > n - at - 8 ? n - at - 8 : (long)sz;
      to->pcm = malloc(len);
      if (to->pcm) {
        memcpy(to->pcm, b + at + 8, len);
        to->channels = channels == 2 ? 2 : 1;
        to->frames = (int)(len / 2 / to->channels);
      }
      break;
    }
    at += 8 + sz + (sz & 1);
  }
  free(b);
}

static int mixer(SceSize args, void *argp) {
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_VOICE, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) return sceKernelExitDeleteThread(0);
  static int16_t out[GRAIN * 2];
  lv_quiet_look();
  int32_t acc[GRAIN * 2];
  for (;;) {
    memset(acc, 0, sizeof acc);
    int any = 0;
    sceKernelLockLwMutex(&mutex_work, 1, NULL);
    for (int v = 0; v < VOICES; v++) {
      Voice *vo = &voices[v];
      if (vo->clip < 0) continue;
      Clip *c = &clips[vo->clip];
      int g = GAIN[vo->clip] * volume / 100 * vo->gain; // (out of 100 * 100)
      int end = vo->cut > 0 && vo->cut < c->frames ? vo->cut : c->frames, fade = vo->fade > 0 ? vo->fade : 960; // (cut short: its last 20 ms faded)
      if (vo->wait >= GRAIN) { vo->wait -= GRAIN; any = 1; continue; } // (not yet: a later note of a chord)
      int i0 = vo->wait; vo->wait = 0;
      for (int i = i0; i < GRAIN && (vo->pos >> 8) < end; i++, vo->pos += vo->step) {
        int f0 = vo->pos >> 8, f1 = f0 + 1 < c->frames ? f0 + 1 : f0, fr = vo->pos & 255;
        int l0 = c->pcm[f0 * c->channels], l1 = c->pcm[f1 * c->channels];
        int r0 = c->channels == 2 ? c->pcm[f0 * 2 + 1] : l0, r1 = c->channels == 2 ? c->pcm[f1 * 2 + 1] : l1;
        int l = l0 + ((l1 - l0) * fr >> 8), r = r0 + ((r1 - r0) * fr >> 8); // (between two samples: in proportion)
        if (vo->soft) { vo->lp_l += (l - vo->lp_l) * (256 - vo->soft) >> 8; vo->lp_r += (r - vo->lp_r) * (256 - vo->soft) >> 8; l = vo->lp_l; r = vo->lp_r; }
        int gg = g;
        if (end < c->frames && end - f0 < fade) gg = g * (end - f0) / fade;
        if (vo->attack > 0 && f0 < vo->attack) gg = gg * f0 / vo->attack;
        acc[i * 2] += l * gg / 10000;
        acc[i * 2 + 1] += r * gg / 10000;
      }
      if ((vo->pos >> 8) >= end) vo->clip = -1;
      if (vo->glide) { vo->step += vo->glide; if (vo->step < 64) vo->step = 64; if (vo->step > 1024) vo->step = 1024; }
      any = 1;
    }
    sceKernelUnlockLwMutex(&mutex_work, 1);
    // (nothing playing: asleep until a sound starts, not waking every few milliseconds to look)
    if (!any) { if (wake >= 0) { sceKernelWaitSema(wake, 1, NULL); lv_quiet_look(); } else sceKernelDelayThread(4000); continue; }
    if (lv_quiet()) memset(acc, 0, sizeof acc);
    for (int i = 0; i < GRAIN * 2; i++) out[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
    sceAudioOutOutput(port, out);
  }
  return 0;
}

void sfx_init(void) {
  for (int v = 0; v < VOICES; v++) voices[v].clip = -1;
  sceKernelCreateLwMutex(&mutex_work, "lv_sfx", 0, 0, NULL);
  wake = sceKernelCreateSema("lv_sfx_wake", 0, 0, 1, NULL);
  ready = 1; // (the mixer, and its audio port, made with the first sound: none while sounds are off)
}
static void mixer_start(void) {
  static int started;
  if (started) return;
  started = 1;
  SceUID t = sceKernelCreateThread("lv_sfx", mixer, 0x10000100 - 10, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
  if (t >= 0) sceKernelStartThread(t, 0, NULL);
}
// The pack: read on a thread of its own from the moment there's a sound to be made (its files, read as the first one
// was asked for, held the screen up a tenth of a second), then swapped in, the mixer held off only for the swap. Asked
// for again meanwhile, the latest wins. A pack missing a sound keeps silence for it.
static char want_pack[32]; // ("": the Vita's own)
static volatile int want_gen = 1, have_gen; // (which one's wanted; which one's here: a flag, set last)
static int asked_gen;
static SceUID pack_sema = -1;
static int late = -1; static unsigned late_at; // (a sound asked for before its pack was here, and when, in ms: mutex_work)
static int start(int id, int pitch, int gain, int wait_ms, int soft, int glide, int attack_ms);
static void pack_read(void) {
  Clip fresh[SFX_COUNT], old[SFX_COUNT];
  int g;
  for (;;) {
    char dir[64];
    sceKernelLockLwMutex(&mutex_work, 1, NULL);
    g = want_gen;
    snprintf(dir, sizeof dir, "app0:sounds%s%s", want_pack[0] ? "/" : "", want_pack);
    sceKernelUnlockLwMutex(&mutex_work, 1);
    memset(fresh, 0, sizeof fresh);
    for (int k = 0; k < SFX_COUNT && g == want_gen; k++) load(&fresh[k], dir, k);
    if (g == want_gen) break;
    for (int k = 0; k < SFX_COUNT; k++) free(fresh[k].pcm); // (another asked for: that one instead)
  }
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  memcpy(old, clips, sizeof clips);
  for (int v = 0; v < VOICES; v++) voices[v].clip = -1;
  memcpy(clips, fresh, sizeof clips);
  flag_set(have_gen, g);
  const int id = (unsigned)(sceKernelGetProcessTimeWide() / 1000) - late_at < 1000 ? late : -1;
  late = -1;
  sceKernelUnlockLwMutex(&mutex_work, 1);
  for (int k = 0; k < SFX_COUNT; k++) free(old[k].pcm);
  if (id >= 0 && fresh[id].pcm) start(id, 256, 100, 0, 0, 0, 0);
}
static int pack_main(SceSize args, void *argp) {
  (void)args; (void)argp;
  for (;;) { sceKernelWaitSema(pack_sema, 1, NULL); pack_read(); }
  return 0;
}
static void pack_ask(void) { // (the one wanted now, unless it's here or being read)
  if (!ready || asked_gen == want_gen) return;
  asked_gen = want_gen;
  if (pack_sema < 0) {
    pack_sema = sceKernelCreateSema("lv_sfx_pack", 0, 0, 1, NULL);
    SceUID t = pack_sema < 0 ? -1 : sceKernelCreateThread("lv_sfx_pack", pack_main, 0x10000100 + 10, 0x8000, 0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) { // (no thread to be had: here, then)
      if (pack_sema >= 0) sceKernelDeleteSema(pack_sema);
      pack_sema = -1;
      pack_read();
      return;
    }
  }
  sceKernelSignalSema(pack_sema, 1);
}
// (the thread that mixes and the pack that's chosen, as the app starts: with the first sound there was, both were made in the
//  middle of what was pressed. Nothing while sounds are off)
void sfx_warm(void) { if (ready && volume) { mixer_start(); if (flag_get(have_gen) != want_gen) pack_ask(); } }
void sfx_pack(const char *pack) {
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  snprintf(want_pack, sizeof want_pack, "%s", pack ? pack : "");
  want_gen++;
  sceKernelUnlockLwMutex(&mutex_work, 1);
  if (volume > 0) pack_ask(); // (sounds off: nothing's read until they're turned on)
}
void sfx_volume(int percent) {
  volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
  if (volume > 0) pack_ask();
}

// A semitone's pitch (256 as made; 12 up is 512)
static int semi(int k) { return (int)(256.0f * powf(2.0f, k / 12.0f) + 0.5f); }
static int prep(int id) {
  if (!ready || id < 0 || id >= SFX_COUNT || volume == 0) return 0;
  mixer_start();
  if (flag_get(have_gen) != want_gen) { // (its pack is on its way: it plays then)
    sceKernelLockLwMutex(&mutex_work, 1, NULL);
    const int here = have_gen == want_gen;
    if (!here) { late = id; late_at = (unsigned)(sceKernelGetProcessTimeWide() / 1000); }
    sceKernelUnlockLwMutex(&mutex_work, 1);
    if (!here) { pack_ask(); return 0; }
  }
  return clips[id].pcm != NULL;
}
static int serial;
// One voice: the clip at a pitch (256 as made), a loudness (percent), after a wait (ms), smoothed (0-255),
// sliding (step per grain) and swelling in (ms); the screen's flavour on top. Its number back (0: none).
static int start(int id, int pitch, int gain, int wait_ms, int soft, int glide, int attack_ms) {
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  int v = 0, oldest = 0;
  for (; v < VOICES && voices[v].clip >= 0; v++)
    if (voices[v].pos > voices[oldest].pos) oldest = v;
  if (v == VOICES) v = oldest; // (all busy: the one furthest along gives way)
  int fl = flavor;
  Voice *vo = &voices[v];
  vo->clip = id;
  vo->pos = 0;
  vo->step = FLAVOR[fl].step * pitch / 256;
  vo->gain = FLAVOR[fl].gain * gain / 100;
  vo->soft = soft > FLAVOR[fl].soft ? soft : FLAVOR[fl].soft;
  vo->cut = FLAVOR[fl].cut_pct ? clips[id].frames * FLAVOR[fl].cut_pct / 100 : 0;
  vo->lp_l = vo->lp_r = 0;
  vo->wait = wait_ms * 48;
  vo->glide = glide;
  vo->attack = attack_ms * 48;
  vo->fade = 0;
  vo->id = ++serial;
  int h = vo->id;
  sceKernelUnlockLwMutex(&mutex_work, 1);
  if (wake >= 0) sceKernelSignalSema(wake, 1); // (at most 1: an extra signal while it's already awake is refused, harmlessly)
  return h;
}

// The tick, as a scroll goes by (a row passed, the selection moved). Asked for slowly, it's the
// pack's tick as made. Asked for fast (a held stick, a flick down a long page), it turns into a patter
// that follows the speed, as UI sound designers advise for continuous scrolling:
// - never the same sound twice running: a round of small pitch steps (round-robin, within about a
//   semitone and a half) with a little chance on top, so it never sounds like a machine gun
// - quicker is a little higher, quieter, shorter and softer: it says how fast it's going without
//   getting louder or busier, and frequent sounds stay short and in the background
// - spaced to at most about one every 70 ms at full speed, a patter in step with the page, not a buzz
// - and when a fast scroll stops, one soft, lower tick says it's landed (sfx_scroll_settle)
static uint64_t tick_fast_at; // (when it last ticked fast: a settle is only heard after one)
static unsigned rnd_state = 0x2545F491u;
static int rnd(int n) { rnd_state = rnd_state * 1664525u + 1013904223u; return (int)((rnd_state >> 16) % (unsigned)n); }
static int semi_f(float k) { return (int)(256.0f * powf(2.0f, k / 12.0f) + 0.5f); }
// (start, with the tail cut short to cut_pct of the clip: a short blip at speed)
static void start_cut(int id, int pitch, int gain, int soft, int cut_pct) {
  int h = start(id, pitch, gain, 0, soft, 0, 0);
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  for (int v = 0; v < VOICES; v++)
    if (voices[v].id == h && voices[v].clip >= 0) {
      int c = clips[id].frames * cut_pct / 100;
      if (voices[v].cut == 0 || c < voices[v].cut) voices[v].cut = c;
    }
  sceKernelUnlockLwMutex(&mutex_work, 1);
}
static void tick(uint64_t now) {
  static uint64_t asked; static float pace = 400; static int rr;
  int dt = now - asked > 400 ? 400 : (int)(now - asked);
  asked = now;
  pace = pace * 0.6f + dt * 0.4f; // (how far apart they're asked for, smoothed)
  // (0 slow, a tick every 160 ms or more; 1 fast, every 40 ms or less)
  float sp = (160 - pace) / 120; sp = sp < 0 ? 0 : sp > 1 ? 1 : sp;
  int gap = (int)(GAP[SFX_TICK] + sp * 25); // (45 ms slow to 70 ms fast)
  if (now - last[SFX_TICK] < (uint64_t)gap) return;
  last[SFX_TICK] = now;
  if (sp <= 0.05f) { start(SFX_TICK, 256, 100, 0, 0, 0, 0); return; } // (slow: as made)
  static const signed char RR[] = {0, 3, -2, 2, -3, 1, -1, 2}; // (the round, in steps of 0.45 semitone)
  float steps = RR[rr++ & 7] * 0.45f + (rnd(5) - 2) * 0.12f; // (about ±1.4 semitones, never the same twice running)
  float rise = sp * 2.5f;                                      // (faster: up to two and a half semitones higher)
  int gain = (int)(100 - sp * 42);                              // (and quieter, to under 60%)
  int soft = (int)(sp * 110);                                   // (and duller: the edge taken off a long run)
  int cut = (int)(100 - sp * 45);                               // (and shorter: a blip, not the whole tick)
  start_cut(SFX_TICK, semi_f(steps + rise), gain, soft, cut);
  if (sp > 0.45f) tick_fast_at = now;
}
void sfx_scroll_settle(void) {
  if (!tick_fast_at) return;
  uint64_t now = sceKernelGetProcessTimeWide() / 1000;
  if (now - tick_fast_at > 350) { tick_fast_at = 0; return; } // (it slowed down by itself long ago)
  tick_fast_at = 0;
  if (!prep(SFX_TICK)) return;
  last[SFX_TICK] = now;
  start(SFX_TICK, semi(-3), 85, 40, 130, 0, 0); // (a little after, lower and rounder: it's landed)
}

volatile unsigned sfx_n_error, sfx_n_nope;
void sfx(int id) {
  if (id == SFX_ERROR) sfx_n_error++;
  if (!prep(id)) return;
  uint64_t now = sceKernelGetProcessTimeWide() / 1000;
  if (id == SFX_TICK) { tick(now); return; }
  int gap = GAP[id], pitch = 256, gain = 100;
  if (now - last[id] < (uint64_t)gap) return;
  if (id == SFX_SAVED) {
    // (saved again soon after: each a step up the scale, to six; a pause starts it over)
    static const signed char SCALE[] = {0, 2, 4, 5, 7, 9};
    static int streak;
    streak = now - last[id] < 6000 ? (streak < 5 ? streak + 1 : 5) : 0;
    pitch = semi(SCALE[streak]);
  }
  last[id] = now;
  start(id, pitch, gain, 0, 0, 0, 0);
}

int sfx_ex(int id, int pitch, int gain, int wait_ms, int soft) {
  if (!prep(id)) return 0;
  return start(id, pitch, gain, wait_ms, soft, 0, 0);
}
void sfx_stop(int h) {
  if (!h) return;
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  for (int v = 0; v < VOICES; v++)
    if (voices[v].id == h && voices[v].clip >= 0) { // (a short fade, not a click)
      Voice *vo = &voices[v];
      vo->fade = 480; vo->cut = (vo->pos >> 8) + 480; vo->glide = 0;
      if (vo->wait) vo->clip = -1;
    }
  sceKernelUnlockLwMutex(&mutex_work, 1);
}
// (a few of their own: each kept from repeating too fast)
static int spaced(uint64_t *at, int ms) {
  uint64_t now = sceKernelGetProcessTimeWide() / 1000;
  if (now - *at < (uint64_t)ms) return 0;
  *at = now; return 1;
}
void sfx_toggle(int on) {
  if (!prep(SFX_TOGGLE)) return;
  static uint64_t at;
  if (!spaced(&at, GAP[SFX_TOGGLE])) return;
  if (on) start(SFX_TOGGLE, semi(2), 100, 0, 0, 0, 0);
  else start(SFX_TOGGLE, semi(-3), 90, 0, 90, 0, 0);
}
void sfx_bump(void) {
  static uint64_t at;
  if (!prep(SFX_TICK) || !spaced(&at, 220)) return;
  start(SFX_TICK, 168, 150, 0, 200, 0, 0); // (low and muffled: a soft thud on the end)
}
void sfx_nope(void) {
  sfx_n_nope++;
  static uint64_t at;
  if (!prep(SFX_BACK) || !spaced(&at, 260)) return;
  start(SFX_BACK, 196, 62, 0, 170, 0, 0); // (dull and short: not an alarm)
}
void sfx_pin_digit(int n) {
  static const signed char PENTA[] = {0, 2, 4, 7, 9, 12};
  if (!prep(SFX_SELECT)) return;
  start(SFX_SELECT, semi(PENTA[n < 0 ? 0 : n > 5 ? 5 : n]), 62, 0, 40, 0, 0);
}
void sfx_pin_ok(void) {
  if (!prep(SFX_SELECT)) return;
  static const signed char CH[] = {0, 4, 7, 12};
  for (int k = 0; k < 4; k++) start(SFX_SELECT, semi(CH[k]), k == 3 ? 80 : 58, k * 70, 30, 0, 0);
}
void sfx_pin_bad(void) {
  if (!prep(SFX_ERROR)) return;
  start(SFX_ERROR, semi(-4), 70, 0, 120, 0, 0);
  start(SFX_ERROR, semi(-6), 70, 140, 140, 0, 0);
}
int sfx_charge(void) {
  if (!prep(SFX_OPEN)) return 0;
  // (low, swelling in and climbing as the hold goes on: about the 0.4 s a hold takes)
  return start(SFX_OPEN, 150, 55, 0, 120, 2, 260);
}
void sfx_arp(int id, int base, const signed char *notes, int n, int gap_ms, int soft, int wait_ms) {
  if (!prep(id)) return;
  for (int k = 0; k < n && k < 6; k++) start(id, semi(base + notes[k]), k == n - 1 ? 85 : 62, wait_ms + k * gap_ms, soft, 0, 0);
}
