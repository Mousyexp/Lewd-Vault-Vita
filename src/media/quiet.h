#pragma once
// Whether the Vita's own volume is all the way down. Its amplifier still lets a little of what's played through then:
// ticks that follow the sound. So nothing but silence is sent to it.
int lv_quiet(void);       // (1: it is. Costs nothing: looked up by a thread of its own, six times a second while anyone asks)
void lv_quiet_look(void); // (looked up at once: before the first sound of a video)

// Told by the volumes read (below 0: not said): a Bluetooth headset has one of its own, and nothing says which of the
// two is heard. The one that moves is: the buttons turn whatever's heard up and down
typedef struct { int sys, bt, by_bt; } LvVolumes;
static inline int lv_quiet_by(LvVolumes *v, int sys, int bt) {
  if (sys >= 0 && v->sys >= 0 && sys != v->sys) v->by_bt = 0;
  else if (bt >= 0 && v->bt >= 0 && bt != v->bt) v->by_bt = 1;
  if (sys >= 0) v->sys = sys;
  if (bt >= 0) v->bt = bt;
  return sys == 0 && !v->by_bt;
}
