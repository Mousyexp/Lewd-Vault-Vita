#pragma once
// The curves things move along, and a spring's sums: kept apart from the app, so they're tested on a PC
// (tests/motion_test.c).
#include "../core/quick.h"

static inline float cv_01(float u) { return u > 0 ? u < 1 ? u : 1 : 0; } // (not a number: 0)
// The part of u from a to b, as 0 to 1
static inline float cv_part(float u, float a, float b) { return cv_01((u - a) / (b - a)); }
// Fast at first, then softer and softer into its place (the higher, the longer it glides)
static inline float cv_out2(float u) { u = 1 - cv_01(u); return 1 - u * u; }
static inline float cv_out3(float u) { u = 1 - cv_01(u); return 1 - u * u * u; }
static inline float cv_in3(float u) { u = cv_01(u); return u * u * u; }
static inline float cv_out5(float u) { u = 1 - cv_01(u); return 1 - u * u * u * u * u; }
// Slow, then fast: what goes away
static inline float cv_in2(float u) { u = cv_01(u); return u * u; }
// Slow at both ends: what stays in sight all the way
static inline float cv_soft(float u) { u = cv_01(u); return u * u * (3 - 2 * u); }
// From rest, off, and a long glide to its stop, as something pushed (k: how much of a glide: 4 a short one, 7 a long one)
static inline float cv_glide(float u, float k) { u = cv_01(u); return (1 - (1 + k * u) * expf(-k * u)) / (1 - (1 + k) * expf(-k)); }
// From rest, on past its place (a sixteenth), and back to it, as something thrown to it and held by a spring
static inline float cv_spring(float u) { u = cv_01(u); return u >= 1 ? 1 : 1 - expf(-7 * u) * (cosf(8 * u) + 0.875f * sinf(8 * u)); }
// A little past its place (a tenth), and back
static inline float cv_back(float u) { u = cv_01(u) - 1; return 1 + 2.7f * u * u * u + 1.7f * u * u; }
// Up and back down, from 0 to 1 to 0
static inline float cv_bump(float u) { u = cv_01(u); return 4 * u * (1 - u); }
// Between a and b
static inline float cv_mix(float a, float b, float u) { return a + (b - a) * u; }

// Something held to its place by a spring: where it is, and how far it goes each frame of the screen
typedef struct { float x, v; } Spring;
// `t` frames of the screen on, toward `to`: worked out exactly, so it goes the same way however long the
// frames are. w: how strong (0.2: there in half a second; 0.4: in a quarter). z: 1, straight there; less, a
// little past it and back (0.7: a twentieth)
static inline void spring_step(Spring *s, float to, float w, float z, float t) {
  const float d = s->x - to;
  if (z >= 1) {
    const float k = s->v + w * d, e = expf(-w * t);
    s->x = to + (d + k * t) * e;
    s->v = (s->v - w * k * t) * e;
  } else {
    const float g = z * w, o = w * sqrtf(1 - z * z), e = expf(-g * t), c = cosf(o * t), n = sinf(o * t);
    const float v = s->v;
    s->x = to + e * (d * c + (v + g * d) / o * n);
    s->v = e * (v * c - (g * v + w * w * d) / o * n);
  }
}
