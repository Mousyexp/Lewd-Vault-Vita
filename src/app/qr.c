// A QR code in the app's colours: what a phone's camera is to open (Google's sign-in, the pages the Vita serves).
// Compiled inside main.c.
#include "../third_party/qrcodegen.h"

// The QR code, made once per address, in the app's colours: rounded modules of deep plum on a blush
// card, the three corner marks as rounded squares in a deep shade of the accent, a heart in the middle.
// It's made with high error correction, so the few modules under the heart are read back; and it stays
// dark on light with plenty of contrast, so a phone reads it as it would a plain one.
static float qr_box(float px, float py, float cx, float cy, float h, float r) { // (a rounded square's distance)
  float dx = fmaxf(fabsf(px - cx) - (h - r), 0), dy = fmaxf(fabsf(py - cy) - (h - r), 0);
  return sqrtf(dx * dx + dy * dy) - r;
}
static float qr_cov(float d) { return fminf(1, fmaxf(0, 0.5f - d)); }
static void draw_qr(const char *text, int x, int y, int size) {
  static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  static char made[160];
  static unsigned made_acc;
  static int ok, n, hole;
  static vita2d_texture *qt;
  const unsigned BGQ = RGBA(255, 240, 246, 255);
  if (strcmp(made, text) || made_acc != ACC) {
    uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    ok = qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_HIGH, 1, 10, qrcodegen_Mask_AUTO, true);
    snprintf(made, sizeof made, "%s", text); made_acc = ACC;
    if (qt) { free_later(qt); qt = NULL; }
    if (ok) {
      n = qrcodegen_getSize(qr);
      hole = n >= 29 ? 2 : 1; // (the heart's square, in modules either side of the middle: 3% of the code or less)
      const int S = 8, N = n * S;
      qt = tex_new(N, N);
      if (qt) {
        uint8_t *d = vita2d_texture_get_datap(qt);
        unsigned st = vita2d_texture_get_stride(qt);
        unsigned fg = RGBA(58, 18, 40, 255), fc = mix_col(with_alpha(ACC, 255), RGBA(40, 10, 25, 255), 0.6f);
        int mid = n / 2;
        for (int py = 0; py < N; py++)
          for (int px = 0; px < N; px++) {
            int c = px / S, r = py / S;
            float fx = px + 0.5f, fy = py + 0.5f, cov = 0; unsigned col = fg;
            int ox = c < 7 ? 0 : c >= n - 7 ? n - 7 : -1, oy = r < 7 ? 0 : r >= n - 7 ? n - 7 : -1;
            if (ox >= 0 && oy >= 0 && !(ox && oy)) { // (a corner mark: a rounded ring and a rounded eye)
              float cx = (ox + 3.5f) * S, cy = (oy + 3.5f) * S;
              float ring = fminf(qr_cov(qr_box(fx, fy, cx, cy, 3.5f * S, 2.0f * S)), 1 - qr_cov(qr_box(fx, fy, cx, cy, 2.5f * S, 1.3f * S)));
              cov = fmaxf(ring, qr_cov(qr_box(fx, fy, cx, cy, 1.5f * S, 0.8f * S)));
              col = fc;
            } else if (abs(c - mid) <= hole && abs(r - mid) <= hole) cov = 0; // (under the heart)
            else if (qrcodegen_getModule(qr, c, r)) cov = qr_cov(qr_box(fx, fy, c * S + S / 2.0f, r * S + S / 2.0f, 0.5f * S, 0.32f * S));
            unsigned o = mix_col(BGQ, col, cov);
            uint8_t *q = d + py * st + px * 4;
            q[0] = o & 255; q[1] = (o >> 8) & 255; q[2] = (o >> 16) & 255; q[3] = 255;
          }
        vita2d_texture_set_filters(qt, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
      }
    }
  }
  if (!ok) return;
  float m = size / (float)(n + 6); // (3 modules of the card's blush on each side)
  rrect(x, y + 2, size, size, 18, RGBA(0, 0, 0, 60));
  rrect(x, y, size, size, 18, BGQ);
  if (qt) vita2d_draw_texture_scale(qt, x + 3 * m, y + 3 * m, m / 8, m / 8);
  else
    for (int r = 0; r < n; r++)
      for (int c = 0; c < n; c++)
        if (qrcodegen_getModule(qr, c, r)) vita2d_draw_rectangle(x + (c + 3) * m, y + (r + 3) * m, m, m, RGBA(58, 18, 40, 255));
  float hx = x + 3 * m + (n / 2 + 0.5f) * m, hy = y + 3 * m + (n / 2 + 0.5f) * m, hr = (hole + 0.5f) * m;
  heart(hx, hy + hr * 0.08f, hr * 1.05f, BGQ);
  heart(hx, hy + hr * 0.08f, hr * 0.82f, with_alpha(ACC, 255));
}
