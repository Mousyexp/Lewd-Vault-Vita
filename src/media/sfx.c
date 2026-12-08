#include "sfx.h"
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define GRAIN 256 // (5 ms at 48 kHz: a tap is heard at once)
#define VOICES 10

static const char *NAMES[SFX_COUNT] = {"tick", "select", "back", "toggle", "open", "close", "tab", "error", "saved",
                                       "done", "delete", "slideshow", "more", "start"};
// how loud each is next to the others (the ticks are many, so soft)
static const int GAIN[SFX_COUNT] = {55, 80, 75, 70, 70, 70, 75, 85, 90, 85, 85, 80, 60, 85};
// the least time between two of the same, in ms (a fast scroll is a patter, not a buzz)
static const int GAP[SFX_COUNT] = {45, 60, 60, 60, 120, 120, 80, 200, 300, 300, 200, 300, 200, 1000};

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
static volatile int volume = 70;
static uint64_t last[SFX_COUNT];
static int ready;
static volatile int clips_loaded; // (the WAVs read the first time a sound plays: none while sounds are off)

// A WAV's samples (16-bit PCM, its data chunk found by name).
static char pack_dir[48] = "app0:sounds"; // (the pack: the Vita's own, or app0:sounds/<pack>)
static void load_into(Clip *dst, int id);
static void load(int id) { load_into(clips, id); }
static void load_into(Clip *dst, int id) {
  char path[96];
  snprintf(path, sizeof path, "%s/%s.wav", pack_dir, NAMES[id]);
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
      dst[id].pcm = malloc(len);
      if (dst[id].pcm) {
        memcpy(dst[id].pcm, b + at + 8, len);
        dst[id].channels = channels == 2 ? 2 : 1;
        dst[id].frames = (int)(len / 2 / dst[id].channels);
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
    if (!any) { if (wake >= 0) sceKernelWaitSema(wake, 1, NULL); else sceKernelDelayThread(4000); continue; }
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
// Another pack: its sounds read on a thread of their own (reading and decoding a pack took the
// screen a moment: the Settings page froze), then swapped in (the mixer held off only for the swap).
// Asked again meanwhile, the latest wins. A pack missing a sound keeps silence for it.
static char want_pack[64];
static volatile int want_gen;
static SceUID pack_sema = -1;
static int pack_main(SceSize args, void *argp) {
  (void)args; (void)argp;
  for (;;) {
    sceKernelWaitSema(pack_sema, 1, NULL);
    int g = want_gen;
    char pk[64];
    sceKernelLockLwMutex(&mutex_work, 1, NULL);
    snprintf(pk, sizeof pk, "%s", want_pack);
    sceKernelUnlockLwMutex(&mutex_work, 1);
    Clip fresh[SFX_COUNT], old[SFX_COUNT];
    memset(fresh, 0, sizeof fresh);
    snprintf(pack_dir, sizeof pack_dir, "%s%s%s", "app0:sounds", pk[0] ? "/" : "", pk);
    for (int k = 0; k < SFX_COUNT && g == want_gen; k++) load_into(fresh, k);
    if (g != want_gen) { for (int k = 0; k < SFX_COUNT; k++) free(fresh[k].pcm); continue; } // (another asked for: that one instead)
    sceKernelLockLwMutex(&mutex_work, 1, NULL);
    memcpy(old, clips, sizeof clips);
    for (int v = 0; v < VOICES; v++) voices[v].clip = -1;
    memcpy(clips, fresh, sizeof clips);
    sceKernelUnlockLwMutex(&mutex_work, 1);
    for (int k = 0; k < SFX_COUNT; k++) free(old[k].pcm);
  }
  return 0;
}
void sfx_pack(const char *pack) {
  if (!clips_loaded || !ready) { snprintf(pack_dir, sizeof pack_dir, "%s%s%s", "app0:sounds", pack && pack[0] ? "/" : "", pack ? pack : ""); return; } // (nothing read yet: the first sound reads this pack)
  sceKernelLockLwMutex(&mutex_work, 1, NULL);
  snprintf(want_pack, sizeof want_pack, "%s", pack ? pack : "");
  want_gen++;
  sceKernelUnlockLwMutex(&mutex_work, 1);
  if (pack_sema < 0) {
    pack_sema = sceKernelCreateSema("lv_sfx_pack", 0, 0, 1, NULL);
    SceUID t = sceKernelCreateThread("lv_sfx_pack", pack_main, 0x10000100 + 10, 0x8000, 0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
    if (pack_sema < 0 || t < 0 || sceKernelStartThread(t, 0, NULL) < 0) { // (no thread: here, as before)
      Clip fresh[SFX_COUNT], old[SFX_COUNT]; memset(fresh, 0, sizeof fresh);
      snprintf(pack_dir, sizeof pack_dir, "%s%s%s", "app0:sounds", pack && pack[0] ? "/" : "", pack ? pack : "");
      for (int k = 0; k < SFX_COUNT; k++) load_into(fresh, k);
      sceKernelLockLwMutex(&mutex_work, 1, NULL);
      memcpy(old, clips, sizeof clips); for (int v = 0; v < VOICES; v++) voices[v].clip = -1; memcpy(clips, fresh, sizeof clips);
      sceKernelUnlockLwMutex(&mutex_work, 1);
      for (int k = 0; k < SFX_COUNT; k++) free(old[k].pcm);
      return;
    }
  }
  sceKernelSignalSema(pack_sema, 1);
}
void sfx_volume(int percent) { volume = percent < 0 ? 0 : percent > 100 ? 100 : percent; }

// A semitone's pitch (256 as made; 12 up is 512)
static int semi(int k) { return (int)(256.0f * powf(2.0f, k / 12.0f) + 0.5f); }
static int prep(int id) {
  if (!ready || id < 0 || id >= SFX_COUNT || volume == 0) return 0;
  if (!clips_loaded) { for (int k = 0; k < SFX_COUNT; k++) load(k); clips_loaded = 1; } // (the first sound: the pack read now)
  mixer_start();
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

volatile unsigned sfx_n_error, sfx_n_nope;
void sfx(int id) {
  if (id == SFX_ERROR) sfx_n_error++;
  if (!prep(id)) return;
  uint64_t now = sceKernelGetProcessTimeWide() / 1000;
  int gap = GAP[id], pitch = 256, gain = 100;
  if (id == SFX_TICK) {
    // (a held direction or a long flick: the ticks asked for come fast, so they're spaced out and
    //  quieter, a soft patter rather than a clatter)
    static uint64_t asked; static int pace = 400;
    int dt = now - asked > 400 ? 400 : (int)(now - asked);
    asked = now; pace = (pace * 3 + dt) / 4;
    if (pace < 120) { gap = 105; gain = 55; pitch = 246; }
  }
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
