// The Vita's own interface sounds (sounds/*.wav, from the system's common resources), mixed on a
// voice port of their own so they never wait for a video's sound.
#pragma once
enum { SFX_TICK, SFX_SELECT, SFX_BACK, SFX_TOGGLE, SFX_OPEN, SFX_CLOSE, SFX_TAB, SFX_ERROR, SFX_SAVED, SFX_DONE,
       SFX_DELETE, SFX_SLIDESHOW, SFX_MORE, SFX_START, SFX_MILK, SFX_COUNT };
void sfx_init(void);
void sfx_warm(void); // (what the first sound needs, made beforehand: under the loading screen)
// Plays a sound (at the volume set: 0 is off). A sound already playing that recently isn't stacked.
// SFX_TICK follows how fast it's asked for: a scroll's patter (sfx.c, tick)
void sfx(int id);
void sfx_volume(int percent);
// The sound pack: "" the Vita's own (sounds/*.wav), else sounds/<pack>/*.wav.
void sfx_pack(const char *pack);
// The sounds' flavour for the screen shown: 0 as they are, 1 soft (looking at something), 2 snappy (the Browser)
void sfx_flavor(int f);
// A sound its own way: pitch (256 as made, 512 an octave up), loudness (percent), after a wait (ms),
// smoothed (0-255). Not kept from repeating. Its number back, for sfx_stop (0: none).
int sfx_ex(int id, int pitch, int gain, int wait_ms, int soft);
void sfx_stop(int handle);
// How many errors (SFX_ERROR) and refusals (sfx_nope) have been asked for, sounds on or off: the
// message shown with one gets its mark from it
extern volatile unsigned sfx_n_error, sfx_n_nope;
// A switch turned on (a little higher) or off (a little lower and duller)
void sfx_toggle(int on);
// A fast scroll (a held stick, a flick) come to rest: one soft, lower tick, if the ticks were coming
// fast just before; otherwise nothing. Fine to call every frame the page is still.
void sfx_scroll_settle(void);
// Pushed past the first or last of something: a soft, low thud
void sfx_bump(void);
// Not allowed, or nothing there: a muted click (the error sound is for things that went wrong)
void sfx_nope(void);
// The PIN pad: a digit (the nth typed, each a note higher), the right PIN (a rising chord), a wrong one
void sfx_pin_digit(int n);
void sfx_pin_ok(void);
void sfx_pin_bad(void);
// A hold building up: a low swell that climbs; stopped with sfx_stop when let go or done
int sfx_charge(void);
// A little tune, after wait_ms: the sound at each note (semitones from base), gap_ms apart
void sfx_arp(int id, int base, const signed char *notes, int n, int gap_ms, int soft, int wait_ms);
