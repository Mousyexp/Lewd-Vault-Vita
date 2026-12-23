// Colours: the vault's theme and the accent.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- colours (the vault's theme picks the accent, as on the phone) ----------
#define RGBA(r, g, b, a) ((unsigned)(r) | (unsigned)(g) << 8 | (unsigned)(b) << 16 | (unsigned)(a) << 24)
static unsigned BG = RGBA(18, 14, 17, 255), SURF = RGBA(34, 27, 32, 255), SURF2 = RGBA(48, 39, 45, 255);
static unsigned TEXT = RGBA(247, 232, 236, 255), DIM = RGBA(190, 170, 180, 255), FAINT = RGBA(120, 105, 114, 255);
static unsigned ACC = RGBA(255, 92, 138, 255), ACC2 = RGBA(255, 160, 110, 255);
static const struct { const char *name; unsigned a, b; } THEMES[] = {
  {"rose", RGBA(255, 92, 138, 255), RGBA(255, 160, 110, 255)}, {"berry", RGBA(214, 70, 160, 255), RGBA(140, 90, 255, 255)},
  {"ocean", RGBA(40, 170, 220, 255), RGBA(60, 220, 190, 255)}, {"sunset", RGBA(255, 120, 70, 255), RGBA(255, 70, 130, 255)},
  {"matcha", RGBA(120, 190, 100, 255), RGBA(200, 220, 120, 255)}, {"cyber", RGBA(0, 230, 200, 255), RGBA(255, 40, 160, 255)},
  {"vaporwave", RGBA(255, 110, 200, 255), RGBA(90, 200, 255, 255)}, {"honey", RGBA(245, 180, 40, 255), RGBA(255, 120, 60, 255)},
  {"noir", RGBA(220, 220, 220, 255), RGBA(150, 150, 160, 255)}, {"galaxy", RGBA(140, 110, 255, 255), RGBA(255, 110, 200, 255)},
};
#define NTHEMES ((int)(sizeof THEMES / sizeof *THEMES)) // (and theme NTHEMES + 1: Custom, cfg.acc_*)
// A colour from hue (degrees), saturation and value (0-1)
static unsigned hsv(float h, float s, float v) {
  h = fmodf(h, 360); if (h < 0) h += 360;
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = v - c, r, g, b;
  if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; } else if (h < 180) { r = 0; g = c; b = x; }
  else if (h < 240) { r = 0; g = x; b = c; } else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
  return RGBA((int)((r + m) * 255 + .5f), (int)((g + m) * 255 + .5f), (int)((b + m) * 255 + .5f), 255);
}
static unsigned with_alpha(unsigned c, int a) { return (c & 0x00FFFFFF) | (unsigned)(a < 0 ? 0 : a > 255 ? 255 : a) << 24; }
// The backgrounds: the page, its cards, their raised parts, and the text's three greys
static const struct { const char *name; unsigned bg, surf, surf2, text, dim, faint; } BGS[] = {
  {"Dark", RGBA(18, 14, 17, 255), RGBA(34, 27, 32, 255), RGBA(48, 39, 45, 255), RGBA(247, 232, 236, 255), RGBA(190, 170, 180, 255), RGBA(120, 105, 114, 255)},
  {"Black (OLED)", RGBA(0, 0, 0, 255), RGBA(18, 16, 18, 255), RGBA(32, 29, 32, 255), RGBA(245, 240, 242, 255), RGBA(180, 172, 176, 255), RGBA(110, 104, 108, 255)},
  {"Midnight", RGBA(12, 16, 28, 255), RGBA(24, 30, 48, 255), RGBA(36, 44, 68, 255), RGBA(232, 238, 250, 255), RGBA(168, 180, 205, 255), RGBA(104, 114, 140, 255)},
  {"Plum", RGBA(26, 14, 30, 255), RGBA(42, 24, 48, 255), RGBA(60, 36, 68, 255), RGBA(248, 232, 250, 255), RGBA(200, 172, 208, 255), RGBA(130, 104, 140, 255)},
};
static const char *SND_PACKS[4] = {"", "soft", "retro", "bubbly"};
static const char *SND_NAMES[4] = {"The Vita's own", "Soft", "Retro (8-bit)", "Bubbly"};
