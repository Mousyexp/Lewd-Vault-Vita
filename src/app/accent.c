// The accent from the picture.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the accent from the picture (Settings: Accent from the picture) ----------
// The picture's own colour: its thumbnail looked at in a 12 x 12 grid, each point weighed by how
// vivid it is (saturation times brightness), the hues averaged round the wheel. Kept bright and
// saturated enough to read on the dark background; the accent glides to it.
static int vivid_of(vita2d_texture *t, float *ph, float *ps) {
  if (!t) return 0;
  const uint8_t *d = sceGxmTextureGetData(&t->gxm_tex);
  int w = vita2d_texture_get_width(t), h = vita2d_texture_get_height(t);
  unsigned stride = sceGxmTextureGetStride(&t->gxm_tex);
  if (!d || w < 4 || h < 4) return 0;
  if (!stride) stride = ((w + 7) & ~7) * 4;
  float sx = 0, sy = 0, wsum = 0, ssum = 0;
  for (int gy = 0; gy < 12; gy++)
    for (int gx = 0; gx < 12; gx++) {
      const uint8_t *p = d + (size_t)(gy * h / 12) * stride + (size_t)(gx * w / 12) * 4;
      float r = p[0] / 255.f, g = p[1] / 255.f, b = p[2] / 255.f;
      float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), c = mx - mn;
      if (mx < 0.2f || c < 0.08f) continue; // (dark or grey: no colour to speak of)
      float s = c / mx, hue;
      if (mx == r) hue = fmodf((g - b) / c, 6); else if (mx == g) hue = (b - r) / c + 2; else hue = (r - g) / c + 4;
      hue *= 60; if (hue < 0) hue += 360;
      float wgt = s * mx; wgt *= wgt;
      sx += cosf(hue * 0.0174533f) * wgt; sy += sinf(hue * 0.0174533f) * wgt; wsum += wgt; ssum += s * wgt;
    }
  if (wsum < 0.02f) return 0;
  float hue = atan2f(sy, sx) / 0.0174533f;
  *ph = hue < 0 ? hue + 360 : hue;
  *ps = ssum / wsum;
  return 1;
}
static void accent_follow(void) {
  static int last_item = -2, has;
  static unsigned target;
  if (!cfg.accpic) return;
  int item = -1;
  if (screen == S_VIEWER && vk >= 0 && vk < nshown) item = shown[vk];
  else if (screen == S_LIBRARY && sel >= 0 && sel < nshown) item = shown[sel];
  if (item != last_item && frame_no % 4 == 0) {
    float h, sat;
    vita2d_texture *t = item >= 0 ? thumb_of(item) : NULL;
    if (item < 0) { has = 0; last_item = item; }
    else if (t) {
      has = vivid_of(t, &h, &sat);
      if (has) target = hsv(h, fminf(0.9f, fmaxf(0.5f, sat)), 0.96f); // (bright and coloured enough to read)
      last_item = item;
    }
  }
  unsigned want = has && item >= 0 ? target : acc_theme;
  if (ACC != want) {
    ACC = mix_col(ACC, want, ease(0.1f)) | 0xFF000000u;
    unsigned dr = abs((int)(ACC & 255) - (int)(want & 255)) + abs((int)((ACC >> 8) & 255) - (int)((want >> 8) & 255)) + abs((int)((ACC >> 16) & 255) - (int)((want >> 16) & 255));
    if (dr < 4) ACC = want;
  }
}
static void warm_icons(void) {
  static SceUID dir = -2;
  static int site = 0;
  for (int n = 0; n < 2; n++) {
    if (dir == -2) dir = sceIoDopen("app0:ui");
    if (dir >= 0) {
      SceIoDirent e;
      memset(&e, 0, sizeof e);
      if (sceIoDread(dir, &e) > 0) {
        char *dot = strrchr(e.d_name, '.');
        if (dot && !strcmp(dot, ".png")) { *dot = 0; char *nm = strdup(e.d_name); if (nm) ui_icon(nm); } // (kept: the table points at it)
        continue;
      }
      sceIoDclose(dir); dir = -1;
    }
    // then the sites': pictures, video sources, comics (their slots as the sites window has them)
    int nv = nvsources();
    if (site < LV_NSITES) { site_icon_named(site, LV_SITES[site].icon); site++; }
    else if (site < LV_NSITES + nv && site - LV_NSITES < 32) { int k = site - LV_NSITES; site_icon_named(32 + k, vsource_icon(k)); site++; }
    else if (site < LV_NSITES + nv + MS_N) { int k = site - LV_NSITES - nv; site_icon_named(64 + k, LV_MSRC[k].icon); site++; }
    else return;
  }
}
