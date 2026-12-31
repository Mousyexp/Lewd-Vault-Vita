#!/usr/bin/env python3
"""The girl in Settings' title row: decor/peace.webp, a sheet with one picture for each of the screen's.

She comes from a GIF of ten drawings, held for 70 to 140 ms each (the old decor/peace.webp, 5x5 pictures of 126x120:
`git show 3f97943:decor/peace.webp`). Fading one into the next showed her arm twice; here it swings: it's moved at its
joints (shoulder, elbow, wrist) from the drawing before and from the one after to where it is in between, and the two are
laid together there. The rest of her follows how each part goes from one drawing to the next. Nothing is drawn anew.

  make-girl.py poses OLD.webp DIR      the ten drawings, each the mean of its pictures in the GIF (less noise)
  make-girl.py larger DIR              twice as large, by waifu2x (the package waifu2x-ncnn-py; the only step that needs it)
  make-girl.py sheet DIR OUT.webp      the pictures in between, at the size the app shows them, sharpened: 64, evenly on
  make-girl.py paced EVEN.webp OUT.webp   from that sheet the one the app has: a picture for each of the screen's on her way
                                       up, slowing down as she gets there, each made between the two of the sheet it falls
                                       between (they're a pixel or two apart). `git show 3f92e8f:decor/peace.webp` is EVEN

Needs numpy, Pillow and opencv-python-headless. src/app/decor.c has the sheet's numbers.
"""
import sys, os
import numpy as np

WAY, ACROSS, FIRST = 78, 9, 5                                 # the app's: her way up, in the screen's pictures; how many across; from which of the 64 (before it her arm hangs all but still)
COLS, HIGH, WIDE = 8, 106, 111                                # the sheet: pictures across, and one's size on the screen
POSES = {1: (1, 2), 3: (3, 4), 5: (5,), 6: (6, 7), 8: (8,), 9: (9,), 10: (10, 11), 12: (12,), 13: (13, 14), 15: range(15, 26)}
WHEN = {1: 0, 3: 170, 5: 290, 6: 395, 8: 495, 9: 575, 10: 690, 12: 800, 13: 895, 15: 1000}  # ms: when she's in each
H, W, PAD = 240, 252, 48                                      # a drawing, once it's twice as large; and some room around it

# Where her arm's joints are in each drawing (shoulder, elbow, wrist, the fingers' tips), and what of the drawing is arm.
JOINTS = {1: [(108, 172), (36, 224), (-33, 274), (-85, 296)], 3: [(106, 170), (18, 186), (-67, 195), (-120, 172)],
          5: [(105, 164), (18, 150), (-48, 98), (-66, 45)], 6: [(107, 162), (24, 121), (12, 34), (29, -22)],
          8: [(107, 165), (33, 115), (52, 28), (97, -4)], 9: [(107, 166), (33, 117), (72, 43), (124, 21)],
          10: [(110, 168), (32, 127), (102, 99), (149, 112)]}
ARM = {1: [(105, 143), (82, 161), (54, 183), (26, 207), (-6, 226), (-6, 262), (62, 262), (87, 229), (105, 209)],
       3: [(105, 141), (84, 149), (40, 159), (20, 166), (-6, 166), (-6, 216), (40, 210), (106, 197)],
       5: [(105, 138), (60, 133), (27, 128), (12, 114), (-6, 104), (-6, 166), (10, 173), (60, 185), (103, 188)],
       6: [(106, 134), (74, 120), (47, 107), (44, 98), (38, 60), (43, 12), (43, -6), (-6, -6), (-6, 104), (6, 143), (58, 168),
           (88, 180), (102, 190)],
       8: [(106, 136), (76, 123), (55, 110), (56, 80), (69, 30), (104, 13), (109, -6), (35, -6), (34, 20), (11, 90), (9, 126),
           (38, 149), (88, 175), (102, 191)],
       9: [(106, 138), (78, 125), (54, 112), (65, 81), (86, 54), (101, 45), (112, 37.5), (121, 35.5), (129, 33.5), (133, 30), (131, 18),
           (124, 2), (60, 2), (35, 60), (8, 110), (9, 130), (38, 151), (88, 176), (102, 191)],
       10: [(110, 146), (80, 138), (56, 131), (76, 117), (92, 112), (112, 120), (126, 121), (143, 133), (153, 133), (152, 124),
            (129, 110), (129, 104), (131, 98), (131, 90), (126, 81), (105, 79), (80, 87), (40, 99), (18, 111), (9, 128), (20, 143),
            (50, 159), (95, 183), (107, 193)]}
# Strands of hair that hang over the arm there, and the skin that's under them.
HAIR = {5: [(80, 100), (114, 100), (114, 150), (84, 150)], 6: [(83, 100), (114, 100), (114, 150), (83, 142)],
        8: [(84, 100), (116, 100), (116, 153), (86, 146)], 9: [(82, 100), (119, 100), (119, 156), (84, 146)],
        10: [(80, 113), (131, 121), (131, 153), (80, 153)]}
SKIN = {5: [(80, 144), (106, 147), (106, 172), (80, 172)], 6: [(70, 131), (107, 144), (107, 172), (70, 160)],
        8: [(70, 132), (106, 146), (106, 172), (70, 160)], 9: [(70, 133), (106, 148), (106, 172), (70, 160)],
        10: [(78, 144), (110, 153), (110, 174), (78, 164)]}
EYE = (133, 100, 19, 17)                                      # the eye she closes, in drawing 9: centre, half its size
HAND = 9                                                      # the only drawing with her whole hand before it's at her face


def poses(sheet, folder):
    from PIL import Image
    a = np.asarray(Image.open(sheet).convert('RGBA')).astype(np.float64)
    h, w = a.shape[0] // 5, a.shape[1] // 5
    one = lambda k: a[(k - 1) // 5 * h:(k - 1) // 5 * h + h, (k - 1) % 5 * w:(k - 1) % 5 * w + w]
    os.makedirs(os.path.join(folder, '1x'), exist_ok=True)
    for k, of in POSES.items():
        p = [one(j) for j in of]
        al = np.mean([q[..., 3] for q in p], axis=0)
        rgb = np.mean([q[..., :3] * q[..., 3:] for q in p], axis=0) / np.maximum(al, 1)[..., None]
        out = np.dstack([np.where(al[..., None] >= 1, rgb, 0), al])
        Image.fromarray(np.clip(out + .5, 0, 255).astype(np.uint8), 'RGBA').save(os.path.join(folder, '1x', '%02d.png' % k))


def larger(folder):
    from PIL import Image
    from waifu2x_ncnn_py import Waifu2x
    up = Waifu2x(gpuid=-1, scale=2, noise=1, model='models-upconv_7_anime_style_art_rgb')
    os.makedirs(os.path.join(folder, '2x'), exist_ok=True)
    for k in POSES:
        a = np.asarray(Image.open(os.path.join(folder, '1x', '%02d.png' % k))).astype(np.float32)
        al, on = a[..., 3:] / 255, []
        for bg in (0, 255):                                   # on black and on white: what differs is how see-through she is
            c = Image.fromarray(np.clip(a[..., :3] * al + bg * (1 - al) + .5, 0, 255).astype(np.uint8))
            on.append(np.asarray(up.process_pil(c)).astype(np.float32))
        A = np.clip(1 - (on[1] - on[0]).mean(axis=2) / 255, 0, 1)
        rgb = np.where(A[..., None] > .02, on[0] / np.maximum(A[..., None], .02), 0)
        out = np.dstack([np.clip(rgb + .5, 0, 255), A * 255 + .5]).astype(np.uint8)
        Image.fromarray(out, 'RGBA').save(os.path.join(folder, '2x', '%02d.png' % k))


class Girl:
    """Pictures are float, premultiplied BGRA, H x W."""

    def __init__(self, folder):
        import cv2
        self.cv = cv2
        self.y, self.x = np.mgrid[0:H, 0:W].astype(np.float32)
        self.dis = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
        self.dis.setFinestScale(0); self.dis.setPatchStride(2); self.dis.setVariationalRefinementIterations(8)
        self.f, self.arm, self.rest, self.hole, self.at, self.flow = {}, {}, {}, {}, {}, {}
        for k in POSES:
            a = cv2.imread(os.path.join(folder, '2x', '%02d.png' % k), cv2.IMREAD_UNCHANGED).astype(np.float32) / 255
            a[..., :3] *= a[..., 3:]
            self.f[k] = a
        for k in JOINTS: self.split(k)

    # --- little helpers
    def poly(self, p):
        m = np.zeros((H * 4, W * 4), np.uint8)
        self.cv.fillPoly(m, [np.round((np.array(p, np.float64) + .5) * 4).astype(np.int32)], 255)
        return self.cv.resize(m, (W, H), interpolation=self.cv.INTER_AREA).astype(np.float32) / 255

    def sample(self, a, mx, my, cubic=True):
        cv = self.cv
        return cv.remap(a, mx.astype(np.float32), my.astype(np.float32), cv.INTER_CUBIC if cubic else cv.INTER_LINEAR,
                        borderMode=cv.BORDER_CONSTANT, borderValue=0)

    @staticmethod
    def light(a): return (a[..., 0] * .114 + a[..., 1] * .587 + a[..., 2] * .299) / np.maximum(a[..., 3], 1e-3)

    @staticmethod
    def step(a, b, x):
        t = np.clip((x - a) / (b - a), 0, 1)
        return t * t * (3 - 2 * t)

    @staticmethod
    def over(top, bottom): return top + bottom * (1 - top[..., 3:])

    # --- one drawing: her arm (going on a little under her shoulder), and the rest of her
    def split(self, k):
        cv, f, arm = self.cv, self.f[k], self.poly(ARM[k])
        hair = np.zeros((H, W), np.float32)
        if k in HAIR:
            hair = np.clip((.655 - self.light(f)) / .05, 0, 1) * (f[..., 3] > .05) * (self.poly(HAIR[k]) > .5)
            n, which, st, _ = cv.connectedComponentsWithStats((hair > .35).astype(np.uint8), connectivity=8)
            big = np.array([i > 0 and st[i, cv.CC_STAT_AREA] > 40 for i in range(n)])
            hair = hair * cv.dilate(big[which].astype(np.uint8), np.ones((3, 3), np.uint8))
        s, e = np.array(JOINTS[k][0], float), np.array(JOINTS[k][1], float)
        u = (s - e) / np.linalg.norm(s - e); n = np.array([-u[1], u[0]])
        whole = np.maximum(arm, self.poly([tuple(s + n * 17 - u * 12), tuple(s + n * 13 + u * 7), tuple(s - n * 13 + u * 7), tuple(s - n * 17 - u * 12)]))
        skin = np.median(f[(arm > .99) & (f[..., 3] > .99) & (self.light(f) > .67)], axis=0)
        under = hair * self.poly(SKIN[k]) if k in SKIN else hair * 0
        self.arm[k] = self.spread(f * whole[..., None] * (1 - hair[..., None]) + skin[None, None] * under[..., None])
        self.hole[k] = arm * (1 - hair)
        self.rest[k] = f * (1 - self.hole[k])[..., None]
        j = JOINTS[k]
        a = [np.arctan2(j[i + 1][1] - j[i][1], j[i + 1][0] - j[i][0]) % (2 * np.pi) for i in range(3)]
        while a[1] < a[0] - np.pi / 2: a[1] += 2 * np.pi
        while a[2] < a[1] - np.pi: a[2] += 2 * np.pi
        self.at[k] = np.array([*j[0], *a, *[np.hypot(j[i + 1][0] - j[i][0], j[i + 1][1] - j[i][1]) for i in range(3)]], float)

    @staticmethod
    def joints(p):
        out = [p[:2]]
        for i in range(3): out.append(out[-1] + p[5 + i] * np.array([np.cos(p[2 + i]), np.sin(p[2 + i])]))
        return out

    def moved(self, k, p, hand_of=None):
        """Drawing k's arm with its joints where p has them: colours, how deep inside it each point is, and how well it's known there."""
        q, x, y = self.at[k], self.x, self.y
        J, K = self.joints(p), self.joints(q)
        mx, my = x - J[0][0] + K[0][0], y - J[0][1] + K[0][1]
        for i in range(3):
            c, s = np.cos(p[2 + i]), np.sin(p[2 + i]); dx, dy = x - J[i][0], y - J[i][1]
            along, across = (dx * c + dy * s) * q[5 + i] / p[5 + i], -dx * s + dy * c
            c, s = np.cos(q[2 + i]), np.sin(q[2 + i]); bx, by = K[i][0] + along * c - across * s, K[i][1] + along * s + across * c
            if i == 0: w = self.step(-6, 26, (x - J[0][0]) * np.cos(p[2]) + (y - J[0][1]) * np.sin(p[2]))
            else: w = self.past(J, i)
            mx, my = mx * (1 - w) + bx * w, my * (1 - w) + by * w
        rgb, deep = self.arm[k]
        near = lambda a: self.cv.remap(a, (mx + PAD).astype(np.float32), (my + PAD).astype(np.float32), self.cv.INTER_LINEAR, borderMode=self.cv.BORDER_REPLICATE)
        edge = np.minimum(np.minimum(mx, W - 1 - mx), np.minimum(my, H - 1 - my)) # (how far from the drawing's own edge)
        return near(rgb), near(deep), self.step(-8, 4, edge)

    def past(self, J, i):
        """Which side of the elbow (1) or the wrist (2)."""
        n = (J[i + 1] - J[i]) / np.linalg.norm(J[i + 1] - J[i]) - (J[i - 1] - J[i]) / np.linalg.norm(J[i - 1] - J[i])
        n = n / max(1e-6, np.linalg.norm(n))
        return self.step(-9, 9, (self.x - J[i][0]) * n[0] + (self.y - J[i][1]) * n[1])

    def spread(self, a):
        """An arm's colours spread past its outline and past the drawing's edge, and how deep inside the arm each point is."""
        cv = self.cv; a = cv.copyMakeBorder(a, PAD, PAD, PAD, PAD, cv.BORDER_REPLICATE); al = a[..., 3]
        rgb = a[..., :3] / np.maximum(al, 1e-3)[..., None]
        d, lab = cv.distanceTransformWithLabels((al < .92).astype(np.uint8), cv.DIST_L2, 5, labelType=cv.DIST_LABEL_PIXEL)
        ys, xs = np.nonzero(al >= .92)
        if len(ys):
            to = np.zeros((lab.max() + 1, 2), int); to[lab[ys, xs]] = np.stack([ys, xs], 1)
            near = to[lab]; rgb = rgb[near[..., 0], near[..., 1]]
        w, h = al.shape[1], al.shape[0]
        big = cv.resize(al, (w * 3, h * 3), interpolation=cv.INTER_LINEAR); on = (big >= .5).astype(np.uint8)
        deep = cv.distanceTransform(on, cv.DIST_L2, 5) - cv.distanceTransform(1 - on, cv.DIST_L2, 5)
        return rgb.astype(np.float32), cv.resize(deep, (w, h), interpolation=cv.INTER_AREA) / 3

    def arm_at(self, a, b, u, p):
        ca, da, ka = self.moved(a, p); cb, db, kb = self.moved(b, p); ch, dh, _ = self.moved(HAND, p); J = self.joints(p)
        # (what lay past one drawing's edge comes from the other; past both, from the one with her whole arm)
        wa, wb, wh = (1 - u) * ka, u * kb, .02 * (1 - np.maximum(ka, kb)); s = wa + wb + wh + 1e-9
        c = (ca * wa[..., None] + cb * wb[..., None] + ch * wh[..., None]) / s[..., None]; d = (da * wa + db * wb + dh * wh) / s
        hand = self.step(-10, 2, (self.x - J[2][0]) * np.cos(p[4]) + (self.y - J[2][1]) * np.sin(p[4]))
        if b == 10: k = float(np.clip((u - .42) / .16, 0, 1)); ch, dh = ca * (1 - k) + cb * k, da * (1 - k) + db * k
        c = c * (1 - hand[..., None]) + ch * hand[..., None]; d = d * (1 - hand) + dh * hand
        al = np.clip(d + .5, 0, 1)
        return np.dstack([np.clip(c, 0, 1) * al[..., None], al]), self.past(J, 1)

    # --- the rest of her: how each part goes from one drawing to the other
    def ways(self, a, b, x, y):
        if (a, b) not in self.flow:
            cv = self.cv
            g = [cv.resize(np.clip((v[..., 0] * .2 + v[..., 1] * .6 + v[..., 2] * .2 + .3 * (1 - v[..., 3])) * 255, 0, 255).astype(np.uint8),
                           (W * 2, H * 2), interpolation=cv.INTER_CUBIC) for v in (x, y)]
            self.flow[(a, b)] = [cv.resize(cv.GaussianBlur(self.dis.calc(g[i], g[1 - i], None), (0, 0), 3), (W, H), interpolation=cv.INTER_AREA) / 2
                                 for i in (0, 1)]
        return self.flow[(a, b)]

    def along(self, a, way, u): return self.sample(a, self.x + way[..., 0] * u, self.y + way[..., 1] * u)

    def rest_at(self, a, b, u):
        A, B, ha, hb = self.rest[a], self.rest[b], self.hole[a], self.hole[b]
        ab, ba = self.ways(a, b, A * (1 - ha[..., None]) + B * ha[..., None], B * (1 - hb[..., None]) + A * hb[..., None])
        if b == 10: A = self.closing(A, u)
        cv = self.cv; wide = [cv.dilate(np.clip(h * 2, 0, 1), np.ones((7, 7), np.uint8)) if b == 10 else np.clip(h * 2, 0, 1) for h in (ha, hb)]
        end = float(self.step(.75, 1, u)); own = [np.clip(h * 2, 0, 1) for h in (ha, hb)]
        va = 1 - (wide[0] * float(self.step(0, .25, u)) + own[0] * (1 - float(self.step(0, .25, u))))
        vb = 1 - (wide[1] * (1 - end) + own[1] * end)
        m = np.full((H, W), u, np.float32)
        if b == 10: # (the eye changes at once, when it's all but shut)
            ex, ey, rx, ry = EYE; near = self.step(1.25, .95, np.hypot((self.x - ex - 4) / rx, (self.y - ey - 5) / ry))
            m = m * (1 - near) + near * float(np.clip((u - .5) / .1 + .5, 0, 1))
        va, vb = np.clip(self.along(va, ba, u), 0, 1), np.clip(self.along(vb, ab, 1 - u), 0, 1)
        wa = (1 - m) * va + 1e-3 * va + 1e-7; wb = m * vb + 1e-3 * vb + 1e-7
        s = wa + wb
        return np.clip(self.along(A, ba, u), 0, 1) * (wa / s)[..., None] + np.clip(self.along(B, ab, 1 - u), 0, 1) * (wb / s)[..., None]

    def closing(self, a, u):
        """Her open eye, its lids coming together."""
        ex, ey, rx, ry = EYE; s = 1 - .8 * float(self.step(0, .5, u)); e = .72
        t = (self.y - ey) / ry; at = np.abs(t)
        src = np.where(at < s * e, at / s, e + (at - s * e) * (1 - e) / (1 - s * e))
        src = np.where(at < 1, np.sign(t) * src, t)
        k = self.step(1, .72, np.abs(self.x - ex) / rx)
        return self.sample(a, self.x, self.y * (1 - k) + (ey + src * ry) * k)

    # --- her at a moment (ms)
    def at_time(self, t):
        ks = list(POSES); i = max(0, min(len(ks) - 2, sum(WHEN[k] <= t for k in ks) - 1))
        a, b = ks[i], ks[i + 1]; u = (t - WHEN[a]) / (WHEN[b] - WHEN[a])
        if b in JOINTS:
            arm, fore = self.arm_at(a, b, u, self.pose(t)); rest = self.rest_at(a, b, u)
            return self.whole(self.over(arm * fore[..., None], self.over(rest, arm)))
        A, B = self.f[a], self.f[b]; ab, ba = self.ways(a, b, A, B)
        return np.clip(self.along(A, ba, u), 0, 1) * (1 - u) + np.clip(self.along(B, ab, 1 - u), 0, 1) * u

    def whole(self, a):
        """Without the odd speck that hangs loose beside her."""
        cv = self.cv; n, which, st, _ = cv.connectedComponentsWithStats((a[..., 3] > .12).astype(np.uint8), connectivity=8)
        loose = np.array([i > 0 and st[i, cv.CC_STAT_AREA] < 160 for i in range(n)])
        return a * (1 - cv.dilate(loose[which].astype(np.uint8), np.ones((3, 3), np.uint8)))[..., None]

    def pose(self, t):
        """The joints at a moment: a smooth line through all the drawings' (it doesn't swing past them)."""
        ks = list(JOINTS); T = np.array([WHEN[k] for k in ks], float); V = np.stack([self.at[k] for k in ks])
        h = np.diff(T); d = np.diff(V, axis=0) / h[:, None]; m = np.zeros_like(V)
        for i in range(1, len(ks) - 1):
            w1, w2 = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]; same = d[i - 1] * d[i] > 0
            m[i] = np.where(same, (w1 + w2) / (w1 / np.where(same, d[i - 1], 1) + w2 / np.where(same, d[i], 1)), 0)
        i = max(0, min(len(ks) - 2, int(np.searchsorted(T, t, 'right')) - 1)); s = (t - T[i]) / h[i]
        return (V[i] * (2 * s**3 - 3 * s**2 + 1) + V[i + 1] * (3 * s**2 - 2 * s**3)
                + m[i] * h[i] * (s**3 - 2 * s**2 + s) + m[i + 1] * h[i] * (s**3 - s**2))


def times():
    """One picture for each of the screen's, coming to rest at both ends (she goes back the way she came)."""
    end, n = max(WHEN.values()), 64
    u = np.linspace(0, 1, n); k = .10                          # (the share of the time it takes to get going, and to stop)
    v = np.minimum(1, np.minimum(u, 1 - u) / k); v = v * v * (3 - 2 * v)
    c = np.concatenate([[0], np.cumsum((v[1:] + v[:-1]) / 2)])
    return c / c[-1] * end


def small(cv2, a):
    """At the size it's shown, and a little sharper."""
    b = cv2.resize(a, (WIDE, HIGH), interpolation=cv2.INTER_AREA)
    b = b + .55 * (b - cv2.GaussianBlur(b, (0, 0), .8))
    al = np.clip(b[..., 3], 0, 1); c = np.clip(b[..., :3], 0, al[..., None])
    return np.dstack([np.where(al[..., None] > 1 / 255, c / np.maximum(al, 1 / 255)[..., None], 0), al])


def sheet(folder, out):
    from PIL import Image
    g = Girl(folder); ts = times(); rows = (len(ts) + COLS - 1) // COLS
    big = np.zeros((rows * (HIGH + 2), COLS * (WIDE + 2), 4), np.float32)
    for i, t in enumerate(ts):
        y, x = i // COLS * (HIGH + 2) + 1, i % COLS * (WIDE + 2) + 1
        big[y:y + HIGH, x:x + WIDE] = small(g.cv, g.at_time(t))[..., [2, 1, 0, 3]]
    Image.fromarray((big * 255 + .5).astype(np.uint8), 'RGBA').save(out, quality=92, method=6, alpha_quality=100)
    print(len(ts), 'pictures,', big.shape[1], 'x', big.shape[0], '-', os.path.getsize(out) >> 10, 'KB')


def paced(even, out):
    import cv2
    from PIL import Image
    a = np.asarray(Image.open(even).convert('RGBA')).astype(np.float32) / 255
    a = np.dstack([a[..., :3] * a[..., 3:], a[..., 3]])
    one = [a[i // COLS * (HIGH + 2) + 1:, i % COLS * (WIDE + 2) + 1:][:HIGH, :WIDE] for i in range(64)]
    dis = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM); dis.setFinestScale(0); dis.setPatchStride(2); dis.setVariationalRefinementIterations(8)
    x4 = lambda v: cv2.resize(v, (WIDE * 4, HIGH * 4), interpolation=cv2.INTER_CUBIC)
    y, x = np.mgrid[0:HIGH * 4, 0:WIDE * 4].astype(np.float32)
    ways = {}
    def between(i, u):
        if u < .02 or i >= 63: return one[min(i, 63)]
        A, B = x4(one[i]), x4(one[i + 1])
        if i not in ways:
            g = [np.clip((v[..., 0] * .3 + v[..., 1] * .5 + v[..., 2] * .2 + .3 * (1 - v[..., 3])) * 255, 0, 255).astype(np.uint8) for v in (A, B)]
            ways[i] = [cv2.GaussianBlur(dis.calc(g[k], g[1 - k], None), (0, 0), 3) for k in (0, 1)]
        ab, ba = ways[i]
        go = lambda v, w, k: cv2.remap(v, x + w[..., 0] * k, y + w[..., 1] * k, cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE)
        m = cv2.resize(np.clip(go(A, ba, u) * (1 - u) + go(B, ab, 1 - u) * u, 0, 1), (WIDE, HIGH), interpolation=cv2.INTER_AREA)
        fine, lo, hi = m - cv2.GaussianBlur(m, (0, 0), .7), 0., 3.           # (as sharp as those either side)
        edges = lambda v: cv2.Laplacian(np.clip(v[..., :3], 0, 1), cv2.CV_32F).var()
        want = edges(one[i]) * (1 - u) + edges(one[i + 1]) * u
        for _ in range(12): k = (lo + hi) / 2; lo, hi = (k, hi) if edges(m + k * fine) < want else (lo, k)
        m = m + lo * fine
        al = np.clip(m[..., 3], 0, 1)
        return np.dstack([np.clip(m[..., :3], 0, al[..., None]), al])
    rows = WAY // ACROSS + 1
    big = np.zeros((rows * (HIGH + 2), ACROSS * (WIDE + 2), 4), np.float32); at = []
    for k in range(WAY + 1):
        u = k / WAY; p = FIRST + (63 - FIRST) * u * (1.35 + u * (.3 - .65 * u)); at.append(p) # (from full speed to rest)
        b = between(int(p), p - int(p)); al = b[..., 3:]
        yy, xx = k // ACROSS * (HIGH + 2) + 1, k % ACROSS * (WIDE + 2) + 1
        big[yy:yy + HIGH, xx:xx + WIDE] = np.dstack([np.where(al > 1 / 255, b[..., :3] / np.maximum(al, 1 / 255), 0), al])
    Image.fromarray((np.clip(big, 0, 1) * 255 + .5).astype(np.uint8), 'RGBA').save(out, quality=92, method=6, alpha_quality=100)
    print(WAY + 1, 'pictures,', big.shape[1], 'x', big.shape[0], '-', os.path.getsize(out) >> 10, 'KB; her arm past the edge up to', sum(p < 27 for p in at), 'less and less from', sum(p < 21 for p in at))


if __name__ == '__main__':
    what = {'poses': poses, 'larger': larger, 'sheet': sheet, 'paced': paced}.get(sys.argv[1] if len(sys.argv) > 1 else '')
    if not what: sys.exit(__doc__)
    what(*sys.argv[2:])
