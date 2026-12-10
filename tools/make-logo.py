# The Vita app's logo (logo.png, 512 x 512 with alpha), made from the zipper heart
# (tools/logo-src.webp, drawn on a flat maroon square): the square is cut away, the hot pink is
# brought round to the soft rose of the app's loading heart, the zipper is
# given a faint blush, a thin light-pink outline goes round it, and the same light pink rims the
# zipper's pieces inside it.
# make-livearea.py and make-livearea.mjs draw everything else from logo.png. It also makes splash.png
# (280 x 270): the logo again, sized for the loading screen, which fills it from the bottom
# (src/screens/unlock.c). Run with python3.
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

here = os.path.dirname(os.path.abspath(__file__))
src = Image.open(os.path.join(here, 'logo-src.webp')).convert('RGB')
a = np.asarray(src).astype(np.float32)
H, W, _ = a.shape

# 1. the shape: everything that is not the maroon, joined to the border, is the heart
bg = np.array([79, 24, 37], np.float32)
dist = np.sqrt(((a - bg) ** 2).sum(-1))
solid = Image.fromarray(((dist > 46) * 255).astype(np.uint8)).copy()   # (its own pixels: a view of the array would not take the fill)
for xy in [(0, 0), (W - 1, 0), (0, H - 1), (W - 1, H - 1)]:
    ImageDraw.floodfill(solid, xy, 128)
m = (np.asarray(solid) != 128).astype(np.float32)          # holes inside the heart stay filled
# a soft, anti-aliased edge: shrink by a pixel, then feather
mask = Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(3)).filter(ImageFilter.GaussianBlur(1.2))
alpha = np.asarray(mask).astype(np.float32) / 255

# 2. the colour: hot pink -> the milder, lighter rose of the loading screen
r, g, b = a[..., 0] / 255, a[..., 1] / 255, a[..., 2] / 255
mx, mn = np.maximum(np.maximum(r, g), b), np.minimum(np.minimum(r, g), b)
sat = np.where(mx > 0, (mx - mn) / np.maximum(mx, 1e-6), 0)
lum = 0.299 * r + 0.587 * g + 0.114 * b
pink = np.clip((sat - 0.25) / 0.25, 0, 1)                  # 0 = the silver zipper, 1 = the heart
# a ramp through the app's own colours, indexed by how light the pixel is
# (milder and lighter than the source's hot pink: the rose of the loading screen's heart, 208,104,125, lifted)
stops = np.array([
    [0.00, 118, 50, 78],    # plum-rose
    [0.30, 206, 92, 124],   # the loading screen's rose, a shade under
    [0.45, 236, 116, 148],
    [0.58, 248, 138, 166],
    [0.72, 253, 170, 192],
    [1.00, 255, 238, 243],  # the gloss
], np.float32)
t = np.clip((lum - 0.18) / 0.72, 0, 1)
ramp = np.stack([np.interp(t, stops[:, 0], stops[:, k]) for k in (1, 2, 3)], -1) / 255
rose = ramp
# the zipper: silver with a blush of pink, like the LiveArea's ice
blush = np.stack([r, g, b], -1) * np.array([1.0, 0.93, 0.96]) + np.array([0.02, 0, 0.01])
col = rose * pink[..., None] + blush * (1 - pink[..., None])

# a gentle plum fall-off toward the bottom tip, as the rest of the app shades
yy = np.linspace(0, 1, H)[:, None]
col *= (1 - 0.12 * np.clip((yy - 0.45) / 0.35, 0, 1))[..., None]

# 3. the zipper's pieces inside the heart rimmed in the light pink of the outline
lightpink = np.array([255, 196, 216], np.float32) / 255
zipm = Image.fromarray((((pink < 0.5) & (m > 0)) * 255).astype(np.uint8))
zipm = zipm.filter(ImageFilter.MinFilter(5)).filter(ImageFilter.MaxFilter(5))   # (the gloss's specks aren't pieces)
zs = np.asarray(zipm.filter(ImageFilter.GaussianBlur(1.0))).astype(np.float32) / 255
zg = np.asarray(zipm.filter(ImageFilter.GaussianBlur(4.8))).astype(np.float32) / 255
rim = np.clip((zg - 0.04) / 0.08, 0, 1) * (1 - zs) * m      # (a ring just outside each piece, in the pink: a bold line)
col = col * (1 - rim[..., None]) + lightpink * rim[..., None]

# 4. a thin light-pink outline round it all (a quarter of the old sticker's)
ow = 11.5                                                  # (in source pixels: the heart is ~650 across)
# (round, not square: the shape blurred wide and cut at a low level grows evenly all round)
grow = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(ow * 0.75))).astype(np.float32) / 255
oa = np.clip((grow - 0.09) / 0.12, 0, 1)
white = lightpink
col = col * alpha[..., None] + white * (1 - alpha[..., None])  # (the outline under the heart's soft edge)
alpha = np.maximum(alpha, oa)

out = np.dstack([np.clip(col, 0, 1) * 255, alpha * 255]).astype(np.uint8)
im = Image.fromarray(out, 'RGBA')
# 5. square it up around the heart, with a little room
x0, y0, x1, y1 = im.getbbox()
side = int(max(x1 - x0, y1 - y0) * 1.06)
cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
sq.alpha_composite(im.crop((cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)))
sq.resize((512, 512), Image.LANCZOS).save(os.path.join(here, '..', 'logo.png'), optimize=True)
print('logo made')

# 6. the loading screen's heart: the logo itself, full colour, 280 x 270, its point near the foot.
#    The screen draws it dark and empty, then fills it from the bottom with this, a wave on top.
SW, SH, SPAN = 280, 270, 252                              # (the texture, and the heart's width in it)
x0, y0, x1, y1 = im.getbbox()
k = SPAN / (x1 - x0)
li = im.crop((x0, y0, x1, y1)).resize((SPAN, round((y1 - y0) * k)), Image.LANCZOS)
sp = Image.new('RGBA', (SW, SH), (0, 0, 0, 0))
sp.alpha_composite(li, ((SW - li.width) // 2, SH - 14 - li.height))
sp.save(os.path.join(here, '..', 'splash.png'), optimize=True)
print('splash made', li.size)
